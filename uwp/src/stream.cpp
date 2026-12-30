#include "stream.h"
#include <cstdlib>
#include <cstring>
#include <thread>
#include <cstdarg>
#include <cstdio>

extern "C" {
#include <libavutil/log.h>
#include <libavutil/pixdesc.h>
}

static ChiakiLog *ffmpeg_log_target = nullptr;

// Decoder errors help to tell a network problem from a decoding problem.
static void ffmpeg_log(void *, int level, const char *format, va_list args)
{
	if(level > AV_LOG_ERROR || !ffmpeg_log_target)
		return;
	char line[512];
	std::vsnprintf(line, sizeof(line), format, args);
	line[std::strcspn(line, "\r\n")] = 0;
	CHIAKI_LOGW(ffmpeg_log_target, "FFmpeg: %s", line);
}

bool Stream::start(const Config &config, Renderer &renderer, ChiakiLog *log, std::string &error)
{
	stop();
	uint8_t regist_key[16], rp_key[16];
	if(config.host.empty() || !from_hex(config.regist_key, regist_key, 16) || !from_hex(config.rp_key, rp_key, 16))
	{
		error = "Find and pair your console first.";
		return false;
	}

	connected = false; quit = false; pin_requested = false; frame_ready = false;
	rumble_left = 0; rumble_right = 0;
	keyboard_opened = false; keyboard_closed = false;
	mbps = 0; loss_percent = 0; shown_fps = 0; dropped = 0;
	described = false; most_slices = 0; frames_shown = 0; reports = 0; loss_sum = 0; loss_samples = 0;
	stats_at = loss_at = std::chrono::steady_clock::now();
	ffmpeg_log_target = log;
	av_log_set_callback(ffmpeg_log);

	const ChiakiCodec codec = config.hevc && !config.ps4 ? CHIAKI_CODEC_H265 : CHIAKI_CODEC_H264;
	AVBufferRef *hw = renderer.create_hw_device();
	if(!hw)
	{
		error = "Could not create the hardware video device.";
		return false;
	}
	ChiakiErrorCode err = chiaki_ffmpeg_decoder_init(&decoder, log, codec, config.fps, "d3d11va", hw, on_frame, this);
	av_buffer_unref(&hw);
	if(err != CHIAKI_ERR_SUCCESS)
	{
		error = "Could not start the hardware video decoder. Try the other video format in Settings.";
		return false;
	}
	chiaki_opus_decoder_init(&opus, log);
	chiaki_opus_decoder_set_cb(&opus, on_audio_settings, on_audio, this);

	ChiakiConnectInfo info{};
	info.ps5 = !config.ps4;
	info.enable_keyboard = true;
	info.host = config.host.c_str();
	std::memcpy(info.regist_key, regist_key, sizeof(info.regist_key));
	std::memcpy(info.morning, rp_key, sizeof(info.morning));
	chiaki_connect_video_profile_preset(&info.video_profile,
			config.resolution == 360 ? CHIAKI_VIDEO_RESOLUTION_PRESET_360p
				: config.resolution == 540 ? CHIAKI_VIDEO_RESOLUTION_PRESET_540p
				: config.resolution == 720 ? CHIAKI_VIDEO_RESOLUTION_PRESET_720p : CHIAKI_VIDEO_RESOLUTION_PRESET_1080p,
			config.fps == 30 ? CHIAKI_VIDEO_FPS_PRESET_30 : CHIAKI_VIDEO_FPS_PRESET_60);
	info.video_profile.codec = codec;
	if(config.bitrate)
		info.video_profile.bitrate = config.bitrate;
	info.video_profile_auto_downgrade = true;
	info.packet_loss_max = 0.05;
	info.enable_idr_on_fec_failure = true;

	err = chiaki_session_init(&session, &info, log);
	if(err == CHIAKI_ERR_SUCCESS)
	{
		chiaki_session_set_event_cb(&session, on_event, this);
		chiaki_session_set_video_sample_cb(&session, on_sample, this);
		ChiakiAudioSink sink;
		chiaki_opus_decoder_get_sink(&opus, &sink);
		chiaki_session_set_audio_sink(&session, &sink);
		err = chiaki_session_start(&session);
		if(err != CHIAKI_ERR_SUCCESS)
			chiaki_session_fini(&session);
	}
	if(err != CHIAKI_ERR_SUCCESS)
	{
		error = std::string("Connection failed: ") + chiaki_error_string(err);
		chiaki_opus_decoder_fini(&opus);
		chiaki_ffmpeg_decoder_fini(&decoder);
		return false;
	}
	running = true;
	return true;
}

void Stream::stop()
{
	if(!running)
		return;
	chiaki_session_stop(&session);
	chiaki_session_join(&session);
	chiaki_session_fini(&session);
	audio.close();
	chiaki_opus_decoder_fini(&opus);
	chiaki_ffmpeg_decoder_fini(&decoder);
	running = false;
}

void Stream::send_login_pin(const std::string &pin)
{
	pin_requested = false;
	if(running)
		chiaki_session_set_login_pin(&session, reinterpret_cast<const uint8_t *>(pin.data()), pin.size());
}

void Stream::rest_console()
{
	if(!running || !connected)
		return;
	chiaki_session_goto_bed(&session);
	// the message is queued for the control thread; give it time to leave
	std::this_thread::sleep_for(std::chrono::milliseconds(500));
}

void Stream::keyboard_submit(const std::string &text)
{
	if(!running)
		return;
	chiaki_session_keyboard_set_text(&session, text.c_str());
	chiaki_session_keyboard_accept(&session);
}

std::string Stream::keyboard_initial_text()
{
	std::lock_guard<std::mutex> guard(message_mutex);
	return keyboard_text;
}

void Stream::update_video(Renderer &renderer)
{
	if(!running)
		return;
	if(frame_ready.exchange(false))
	{
		int32_t lost = 0;
		ChiakiFfmpegFrame frame = chiaki_ffmpeg_decoder_pull_frame(&decoder, &lost);
		dropped += lost;
		if(frame.frame)
		{
			if(!described)
			{
				const char *space = av_color_space_name(frame.frame->colorspace), *range = av_color_range_name(frame.frame->color_range);
				CHIAKI_LOGI(decoder.log, "First picture: %dx%d, colours %s, range %s",
						frame.frame->width, frame.frame->height, space ? space : "?", range ? range : "?");
				described = true;
			}
			renderer.set_video_frame(frame.frame);
			av_frame_free(&frame.frame);
			frames_shown++;
		}
	}

	const auto now = std::chrono::steady_clock::now();
	if(now - loss_at >= std::chrono::milliseconds(200)) // the library measures loss at this interval
	{
		loss_at = now;
		loss_sum += session.stream_connection.congestion_control.packet_loss;
		loss_samples++;
	}
	const double elapsed = std::chrono::duration<double>(now - stats_at).count();
	if(elapsed < 1)
		return;
	mbps = session.stream_connection.measured_bitrate;
	loss_percent = loss_samples ? loss_sum / loss_samples * 100 : 0;
	shown_fps = int(frames_shown / elapsed + 0.5);
	stats_at = now;
	frames_shown = 0; loss_sum = 0; loss_samples = 0;
	if(described && ++reports % 10 == 0)
		CHIAKI_LOGI(decoder.log, "Stream: %.1f Mbit/s, %d fps, %.1f%% lost, %d frames dropped", mbps, shown_fps, loss_percent, dropped);
}

std::string Stream::quit_message()
{
	std::lock_guard<std::mutex> guard(message_mutex);
	return message;
}

void Stream::on_event(ChiakiEvent *event, void *user)
{
	auto *self = static_cast<Stream *>(user);
	switch(event->type)
	{
		case CHIAKI_EVENT_CONNECTED:
			self->connected = true;
			break;
		case CHIAKI_EVENT_LOGIN_PIN_REQUEST:
			self->pin_requested = true;
			break;
		case CHIAKI_EVENT_KEYBOARD_OPEN:
		{
			std::lock_guard<std::mutex> guard(self->message_mutex);
			self->keyboard_text = event->keyboard.text_str ? event->keyboard.text_str : "";
			self->keyboard_opened = true;
			break;
		}
		case CHIAKI_EVENT_KEYBOARD_REMOTE_CLOSE:
			self->keyboard_closed = true;
			break;
		case CHIAKI_EVENT_RUMBLE:
			self->rumble_left = event->rumble.left;
			self->rumble_right = event->rumble.right;
			break;
		case CHIAKI_EVENT_QUIT:
		{
			std::lock_guard<std::mutex> guard(self->message_mutex);
			self->message = std::string("Session ended: ") + chiaki_quit_reason_string(event->quit.reason);
			if(event->quit.reason_str)
				self->message += std::string(" (") + event->quit.reason_str + ")";
			self->quit = true;
			break;
		}
		default:
			break;
	}
}

// Decoders have a limit on slices per picture, and going over it leaves the bottom green. Log the highest number seen.
bool Stream::on_sample(uint8_t *buf, size_t size, int32_t frames_lost, bool recovered, void *user)
{
	auto *self = static_cast<Stream *>(user);
	const bool h264 = self->decoder.av_codec->id == AV_CODEC_ID_H264;
	int slices = 0;
	for(size_t i = 2; i + 1 < size; i++)
	{
		if(buf[i] > 1) { i += 2; continue; } // no start code can end in the next two bytes
		if(buf[i] != 1 || buf[i - 1] || buf[i - 2])
			continue;
		const int type = h264 ? buf[i + 1] & 31 : buf[i + 1] >> 1 & 63;
		slices += h264 ? type == 1 || type == 5 : type < 32;
	}
	if(slices > self->most_slices)
	{
		self->most_slices = slices;
		CHIAKI_LOGI(self->decoder.log, "Most slices in one picture so far: %d (%d KB)", slices, int(size / 1024));
	}
	return chiaki_ffmpeg_decoder_video_sample_cb(buf, size, frames_lost, recovered, &self->decoder);
}

void Stream::on_frame(ChiakiFfmpegDecoder *, void *user) { static_cast<Stream *>(user)->frame_ready = true; }

void Stream::on_audio_settings(uint32_t channels, uint32_t rate, void *user)
{
	static_cast<Stream *>(user)->audio.open(channels, rate);
}

void Stream::on_audio(int16_t *pcm, size_t samples, void *user)
{
	static_cast<Stream *>(user)->audio.push(pcm, samples);
}

bool Console::discover(ChiakiLog *log)
{
	cancel();
	if(chiaki_discovery_init(&discovery, log, AF_INET) != CHIAKI_ERR_SUCCESS)
		return false;
	found_address.clear();
	found_name.clear();
	if(chiaki_discovery_thread_start(&discovery_thread, &discovery, on_host, this) != CHIAKI_ERR_SUCCESS)
	{
		chiaki_discovery_fini(&discovery);
		return false;
	}
	const struct { uint16_t port; const char *version; } targets[] = {
		{ CHIAKI_DISCOVERY_PORT_PS5, CHIAKI_DISCOVERY_PROTOCOL_VERSION_PS5 },
		{ CHIAKI_DISCOVERY_PORT_PS4, CHIAKI_DISCOVERY_PROTOCOL_VERSION_PS4 },
	};
	for(const auto &t : targets)
	{
		sockaddr_in addr{};
		addr.sin_family = AF_INET;
		addr.sin_addr.s_addr = INADDR_BROADCAST;
		addr.sin_port = htons(t.port);
		ChiakiDiscoveryPacket packet{};
		packet.cmd = CHIAKI_DISCOVERY_CMD_SRCH;
		packet.protocol_version = const_cast<char *>(t.version);
		chiaki_discovery_send(&discovery, &packet, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
	}
	searching = true;
	deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
	return true;
}

bool Console::wake(const Config &config, ChiakiLog *log)
{
	uint8_t key[16];
	if(config.host.empty() || !from_hex(config.regist_key, key, 16))
		return false;
	// the regist key is ASCII hex, zero padded; the wake credential is its numeric value
	const std::string ascii(reinterpret_cast<const char *>(key), sizeof(key));
	const uint64_t credential = std::strtoull(ascii.c_str(), nullptr, 16);
	return chiaki_discovery_wakeup(log, nullptr, config.host.c_str(), credential, !config.ps4) == CHIAKI_ERR_SUCCESS;
}

bool Console::regist(const Config &config, uint32_t pin, ChiakiLog *log)
{
	cancel();
	ChiakiRegistInfo info{};
	info.target = config.ps4 ? CHIAKI_TARGET_PS4_10 : CHIAKI_TARGET_PS5_1;
	info.host = config.host.c_str(); // copied by chiaki_regist_start
	info.broadcast = false;
	info.pin = pin;
	if(config.host.empty() || !decode_account_id(config.account_id, info.psn_account_id))
		return false;
	regist_result = 0;
	if(chiaki_regist_start(&registration, log, &info, on_regist, this) != CHIAKI_ERR_SUCCESS)
		return false;
	registering = true;
	deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
	return true;
}

void Console::cancel()
{
	if(searching)
	{
		chiaki_discovery_thread_stop(&discovery_thread);
		chiaki_discovery_fini(&discovery);
		searching = false;
	}
	if(registering)
	{
		chiaki_regist_stop(&registration);
		chiaki_regist_fini(&registration);
		registering = false;
	}
}

std::string Console::poll(Config &config)
{
	const bool expired = std::chrono::steady_clock::now() > deadline;
	if(searching && expired)
	{
		cancel();
		std::lock_guard<std::mutex> guard(mutex);
		if(found_address.empty())
			return "No console answered. Turn it on, or enter its address in Settings.";
		config.host = found_address;
		if(config.ps4 == found_ps5) // console type changed: old pairing no longer applies
		{
			config.ps4 = !found_ps5;
			config.regist_key.clear();
			config.rp_key.clear();
			config.nickname.clear();
		}
		return "Found " + found_name + " at " + found_address;
	}
	if(registering && (regist_result != 0 || expired))
	{
		const bool ok = regist_result == 1;
		cancel();
		if(!ok)
			return "Pairing failed. Check the PIN, account ID and address.";
		std::lock_guard<std::mutex> guard(mutex);
		config.regist_key = to_hex(reinterpret_cast<const uint8_t *>(registered.rp_regist_key), sizeof(registered.rp_regist_key));
		config.rp_key = to_hex(registered.rp_key, sizeof(registered.rp_key));
		config.nickname.assign(registered.server_nickname,
				strnlen(registered.server_nickname, sizeof(registered.server_nickname)));
		return "Paired with " + config.nickname;
	}
	return std::string();
}

void Console::on_host(ChiakiDiscoveryHost *host, void *user)
{
	auto *self = static_cast<Console *>(user);
	if(!host->host_addr)
		return;
	std::lock_guard<std::mutex> guard(self->mutex);
	const bool ps5 = chiaki_discovery_host_is_ps5(host);
	if(!self->found_address.empty() && !ps5)
		return; // prefer a PS5 when both answer
	self->found_ps5 = ps5;
	self->found_address = host->host_addr;
	self->found_name = host->host_name ? host->host_name : "console";
}

void Console::on_regist(ChiakiRegistEvent *event, void *user)
{
	auto *self = static_cast<Console *>(user);
	if(event->type == CHIAKI_REGIST_EVENT_TYPE_FINISHED_SUCCESS)
	{
		std::lock_guard<std::mutex> guard(self->mutex);
		self->registered = *event->registered_host;
		self->regist_result = 1;
	}
	else
		self->regist_result = -1;
}

#pragma once
// chiaki headers first: they pull in winsock2 before windows.h
#include <chiaki/session.h>
#include <chiaki/discovery.h>
#include <chiaki/regist.h>
#include <chiaki/opusdecoder.h>
#include <chiaki/ffmpegdecoder.h>

#include "audio.h"
#include "config.h"
#include "renderer.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>

// One Remote Play session: network, video decode and audio.
class Stream
{
public:
	~Stream() { stop(); }
	bool start(const Config &config, Renderer &renderer, ChiakiLog *log, std::string &error);
	void stop();
	bool active() const { return running; }
	void send(ChiakiControllerState state) { if(running) chiaki_session_set_controller_state(&session, &state); }
	void send_login_pin(const std::string &pin);
	void update_video(Renderer &renderer);
	// Updated about once a second
	double mbps = 0, loss_percent = 0;
	int shown_fps = 0, dropped = 0;
	void rest_console();
	void keyboard_submit(const std::string &text);
	void keyboard_reject() { if(running) chiaki_session_keyboard_reject(&session); }
	std::string keyboard_initial_text();

	std::atomic<bool> connected{false}, quit{false}, pin_requested{false};
	std::atomic<bool> keyboard_opened{false}, keyboard_closed{false};
	std::atomic<uint8_t> rumble_left{0}, rumble_right{0};
	std::string quit_message();

private:
	static void on_event(ChiakiEvent *event, void *user);
	static bool on_sample(uint8_t *buf, size_t size, int32_t frames_lost, bool recovered, void *user);
	static void on_frame(ChiakiFfmpegDecoder *decoder, void *user);
	static void on_audio_settings(uint32_t channels, uint32_t rate, void *user);
	static void on_audio(int16_t *pcm, size_t samples, void *user);

	ChiakiSession session{};
	ChiakiFfmpegDecoder decoder{};
	ChiakiOpusDecoder opus{};
	AudioOutput audio;
	std::atomic<bool> frame_ready{false};
	bool running = false, described = false;
	int frames_shown = 0, reports = 0;
	int most_slices = 0; // only used by the network thread while streaming
	double loss_sum = 0;
	int loss_samples = 0;
	std::chrono::steady_clock::time_point stats_at, loss_at;
	std::mutex message_mutex;
	std::string message, keyboard_text;
};

// LAN search, wake-up and first-time registration.
class Console
{
public:
	~Console() { cancel(); }
	bool discover(ChiakiLog *log);
	bool wake(const Config &config, ChiakiLog *log);
	bool regist(const Config &config, uint32_t pin, ChiakiLog *log);
	void cancel();
	bool busy() const { return searching || registering; }
	// Call each frame. Returns a status line once when an operation ends, else empty.
	std::string poll(Config &config);

private:
	static void on_host(ChiakiDiscoveryHost *host, void *user);
	static void on_regist(ChiakiRegistEvent *event, void *user);

	ChiakiDiscovery discovery{};
	ChiakiDiscoveryThread discovery_thread{};
	ChiakiRegist registration{};
	ChiakiRegisteredHost registered{};
	bool searching = false, registering = false;
	std::chrono::steady_clock::time_point deadline;
	std::mutex mutex;
	std::string found_address, found_name;
	bool found_ps5 = true;
	std::atomic<int> regist_result{0}; // 1 success, -1 failure
};

#include "audio.h"

bool AudioOutput::open(uint32_t ch, uint32_t rate)
{
	close();
	std::lock_guard<std::mutex> guard(mutex);
	if(FAILED(XAudio2Create(engine.put(), 0, XAUDIO2_DEFAULT_PROCESSOR)))
		return false;
	if(FAILED(engine->CreateMasteringVoice(&master)))
		return false;
	WAVEFORMATEX format = {};
	format.wFormatTag = WAVE_FORMAT_PCM;
	format.nChannels = static_cast<WORD>(ch);
	format.nSamplesPerSec = rate;
	format.wBitsPerSample = 16;
	format.nBlockAlign = static_cast<WORD>(ch * 2);
	format.nAvgBytesPerSec = rate * ch * 2;
	if(FAILED(engine->CreateSourceVoice(&source, &format)) || FAILED(source->Start()))
		return false;
	channels = ch;
	return true;
}

void AudioOutput::push(const int16_t *pcm, size_t samples)
{
	std::lock_guard<std::mutex> guard(mutex);
	if(!source || !samples)
		return;
	XAUDIO2_VOICE_STATE state;
	source->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
	if(state.BuffersQueued >= 12) // about 120 ms of 10 ms packets
		return;
	auto &data = buffers[next];
	next = (next + 1) % buffers.size();
	data.assign(pcm, pcm + samples * channels);
	XAUDIO2_BUFFER buffer = {};
	buffer.AudioBytes = static_cast<UINT32>(data.size() * sizeof(int16_t));
	buffer.pAudioData = reinterpret_cast<const BYTE *>(data.data());
	source->SubmitSourceBuffer(&buffer);
}

void AudioOutput::close()
{
	std::lock_guard<std::mutex> guard(mutex);
	if(source) { source->DestroyVoice(); source = nullptr; }
	if(master) { master->DestroyVoice(); master = nullptr; }
	engine = nullptr;
}

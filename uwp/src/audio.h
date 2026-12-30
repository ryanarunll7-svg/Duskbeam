#pragma once
#include <xaudio2.h>
#include <winrt/base.h>
#include <array>
#include <cstdint>
#include <mutex>
#include <vector>

// Low-latency PCM playback. Drops audio instead of letting latency grow.
class AudioOutput
{
public:
	~AudioOutput() { close(); }
	bool open(uint32_t channels, uint32_t rate);
	void push(const int16_t *pcm, size_t samples_per_channel);
	void close();

private:
	std::mutex mutex;
	winrt::com_ptr<IXAudio2> engine;
	IXAudio2MasteringVoice *master = nullptr;
	IXAudio2SourceVoice *source = nullptr;
	std::array<std::vector<int16_t>, 16> buffers;
	size_t next = 0;
	uint32_t channels = 0;
};

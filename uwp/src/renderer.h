#pragma once
#include <d3d11_4.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <dxgi1_3.h>
#include <winrt/base.h>
#include "canvas.h"
#include <functional>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

class Renderer
{
public:
	void init(::IUnknown *core_window, unsigned width, unsigned height);
	// New reference for the FFmpeg decoder, sharing this D3D11 device. Null on failure.
	AVBufferRef *create_hw_device() const;
	bool can_decode_hevc() const;
	void set_video_frame(AVFrame *frame);
	void clear_video() { video_width = video_height = 0; }
	bool has_video() const { return video_width != 0; }

	// Clears, draws the last video frame, then the UI on top (may be empty), and presents with vsync.
	void render(const std::function<void(Canvas &)> &ui);
	void trim() { if(device) device.as<IDXGIDevice3>()->Trim(); } // required on suspend

private:
	void lock();
	void unlock();
	void draw_video();
	void set_colors(const AVFrame *frame);

	unsigned width = 0, height = 0, video_width = 0, video_height = 0;
	winrt::com_ptr<ID3D11Device> device;
	winrt::com_ptr<ID3D11DeviceContext> context;
	winrt::com_ptr<IDXGISwapChain1> swapchain;
	winrt::com_ptr<ID3D11RenderTargetView> target;
	winrt::com_ptr<ID2D1DeviceContext> d2d;
	winrt::com_ptr<ID2D1Bitmap1> d2d_target;
	winrt::com_ptr<IDWriteFactory> dwrite;
	winrt::com_ptr<ID3D11VertexShader> vs;
	winrt::com_ptr<ID3D11PixelShader> ps;
	winrt::com_ptr<ID3D11SamplerState> sampler;
	winrt::com_ptr<ID3D11Texture2D> video;
	winrt::com_ptr<ID3D11ShaderResourceView> luma, chroma;
	winrt::com_ptr<ID3D11Buffer> colors; // YUV to RGB conversion for the pixel shader
	int color_space = -1, color_range = -1;
	Canvas canvas;
	// FFmpeg's lock, shared with the decoder once a hw device exists
	mutable void (*lock_fn)(void *) = nullptr;
	mutable void (*unlock_fn)(void *) = nullptr;
	mutable void *lock_ctx = nullptr;
	mutable AVBufferRef *lock_owner = nullptr;

public:
	~Renderer() { av_buffer_unref(&lock_owner); }
};

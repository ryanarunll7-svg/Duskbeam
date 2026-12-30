#include "renderer.h"
#include "startup_log.h"
#include "vs_main.h" // generated from shaders.hlsl
#include "ps_main.h"
#include <algorithm>

extern "C" {
#include <libavutil/hwcontext_d3d11va.h>
}

using winrt::check_hresult;

void Renderer::init(::IUnknown *core_window, unsigned w, unsigned h)
{
	width = w;
	height = h;
	startup_log::mark("  Direct3D device");
	// Xbox gives "App" type packages only level 10; "Game" type gets 11.
	const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
			D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
	check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
			D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
			levels, ARRAYSIZE(levels), D3D11_SDK_VERSION, device.put(), nullptr, context.put()));
	startup_log::mark(("  feature level " + std::to_string(device->GetFeatureLevel() >> 8)).c_str());
	// decode and render happen on different threads
	device.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);

	auto dxgi_device = device.as<IDXGIDevice>();
	winrt::com_ptr<IDXGIAdapter> adapter;
	check_hresult(dxgi_device->GetAdapter(adapter.put()));
	winrt::com_ptr<IDXGIFactory2> factory;
	check_hresult(adapter->GetParent(__uuidof(IDXGIFactory2), factory.put_void()));

	DXGI_SWAP_CHAIN_DESC1 desc = {};
	desc.Width = width;
	desc.Height = height;
	desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
	desc.BufferCount = 2;
	desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
	startup_log::mark("  swap chain");
	check_hresult(factory->CreateSwapChainForCoreWindow(device.get(), core_window, &desc, nullptr, swapchain.put()));

	winrt::com_ptr<ID3D11Texture2D> back;
	check_hresult(swapchain->GetBuffer(0, __uuidof(ID3D11Texture2D), back.put_void()));
	check_hresult(device->CreateRenderTargetView(back.get(), nullptr, target.put()));

	startup_log::mark("  Direct2D");
	winrt::com_ptr<ID2D1Factory1> d2d_factory;
	check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
			nullptr, d2d_factory.put_void()));
	winrt::com_ptr<ID2D1Device> d2d_device;
	check_hresult(d2d_factory->CreateDevice(dxgi_device.get(), d2d_device.put()));
	check_hresult(d2d_device->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, d2d.put()));
	auto surface = back.as<IDXGISurface>();
	D2D1_BITMAP_PROPERTIES1 props = {};
	props.pixelFormat = { DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE };
	props.dpiX = props.dpiY = 96.0f;
	props.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
	check_hresult(d2d->CreateBitmapFromDxgiSurface(surface.get(), &props, d2d_target.put()));
	d2d->SetTarget(d2d_target.get());
	startup_log::mark("  DirectWrite");
	check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
			reinterpret_cast<::IUnknown **>(dwrite.put_void())));

	startup_log::mark("  shaders");
	check_hresult(device->CreateVertexShader(vs_main_code, sizeof(vs_main_code), nullptr, vs.put()));
	check_hresult(device->CreatePixelShader(ps_main_code, sizeof(ps_main_code), nullptr, ps.put()));
	D3D11_SAMPLER_DESC sd = {};
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sd.MaxLOD = D3D11_FLOAT32_MAX;
	check_hresult(device->CreateSamplerState(&sd, sampler.put()));
	const CD3D11_BUFFER_DESC cb(sizeof(float) * 8, D3D11_BIND_CONSTANT_BUFFER);
	check_hresult(device->CreateBuffer(&cb, nullptr, colors.put()));
	canvas.init(d2d.get(), dwrite.get());
}

AVBufferRef *Renderer::create_hw_device() const
{
	AVBufferRef *ref = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
	if(!ref)
		return nullptr;
	auto *hw = reinterpret_cast<AVD3D11VADeviceContext *>(reinterpret_cast<AVHWDeviceContext *>(ref->data)->hwctx);
	hw->device = device.get();
	hw->device->AddRef(); // FFmpeg releases it
	if(av_hwdevice_ctx_init(ref) < 0)
	{
		av_buffer_unref(&ref);
		return nullptr;
	}
	av_buffer_unref(&lock_owner);
	lock_owner = av_buffer_ref(ref); // keeps lock_ctx alive
	lock_fn = hw->lock;
	unlock_fn = hw->unlock;
	lock_ctx = hw->lock_ctx;
	return ref;
}

bool Renderer::can_decode_hevc() const
{
	const auto video_device = device.try_as<ID3D11VideoDevice>();
	BOOL supported = FALSE;
	return video_device && SUCCEEDED(video_device->CheckVideoDecoderFormat(&D3D11_DECODER_PROFILE_HEVC_VLD_MAIN, DXGI_FORMAT_NV12, &supported))
			&& supported;
}

void Renderer::lock() { if(lock_fn) lock_fn(lock_ctx); }
void Renderer::unlock() { if(unlock_fn) unlock_fn(lock_ctx); }

// Follow what the stream says about its colours. Without that information, assume HD video (BT.709, limited range).
void Renderer::set_colors(const AVFrame *frame)
{
	if(frame->colorspace == color_space && frame->color_range == color_range)
		return;
	color_space = frame->colorspace;
	color_range = frame->color_range;
	float kr = 0.2126f, kb = 0.0722f;
	if(color_space == AVCOL_SPC_BT470BG || color_space == AVCOL_SPC_SMPTE170M) { kr = 0.299f; kb = 0.114f; }
	else if(color_space == AVCOL_SPC_BT2020_NCL) { kr = 0.2627f; kb = 0.0593f; }
	const bool full = color_range == AVCOL_RANGE_JPEG;
	const float kg = 1 - kr - kb, scale = full ? 1.0f : 255.0f / 224;
	const float values[8] = {
		full ? 1.0f : 255.0f / 219, full ? 0.0f : 16.0f / 255, 128.0f / 255, 0,
		scale * 2 * (1 - kr), scale * 2 * (1 - kr) * kr / kg, scale * 2 * (1 - kb) * kb / kg, scale * 2 * (1 - kb),
	};
	context->UpdateSubresource(colors.get(), 0, nullptr, values, 0, 0);
}

void Renderer::set_video_frame(AVFrame *frame)
{
	if(!frame || frame->format != AV_PIX_FMT_D3D11 || !frame->hw_frames_ctx
			|| reinterpret_cast<AVHWFramesContext *>(frame->hw_frames_ctx->data)->sw_format != AV_PIX_FMT_NV12)
		return;
	auto *source = reinterpret_cast<ID3D11Texture2D *>(frame->data[0]);
	const UINT slice = static_cast<UINT>(reinterpret_cast<intptr_t>(frame->data[1]));
	const unsigned w = frame->width & ~1, h = frame->height & ~1;

	// Decoder surfaces are not sampleable, so copy into our own NV12 texture.
	if(w != video_width || h != video_height)
	{
		video = nullptr; luma = nullptr; chroma = nullptr;
		D3D11_TEXTURE2D_DESC td = {};
		td.Width = w; td.Height = h;
		td.MipLevels = 1; td.ArraySize = 1;
		td.Format = DXGI_FORMAT_NV12;
		td.SampleDesc.Count = 1;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		check_hresult(device->CreateTexture2D(&td, nullptr, video.put()));
		D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
		view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		view.Texture2D.MipLevels = 1;
		view.Format = DXGI_FORMAT_R8_UNORM;
		check_hresult(device->CreateShaderResourceView(video.get(), &view, luma.put()));
		view.Format = DXGI_FORMAT_R8G8_UNORM;
		check_hresult(device->CreateShaderResourceView(video.get(), &view, chroma.put()));
		video_width = w;
		video_height = h;
	}
	const D3D11_BOX box = { 0, 0, 0, w, h, 1 };
	lock();
	set_colors(frame);
	context->CopySubresourceRegion(video.get(), 0, 0, 0, 0, source, slice, &box);
	unlock();
}

void Renderer::draw_video()
{
	const float scale = std::min(float(width) / video_width, float(height) / video_height);
	D3D11_VIEWPORT vp = {};
	vp.Width = video_width * scale;
	vp.Height = video_height * scale;
	vp.TopLeftX = (width - vp.Width) / 2;
	vp.TopLeftY = (height - vp.Height) / 2;
	vp.MaxDepth = 1;
	context->RSSetViewports(1, &vp);
	context->IASetInputLayout(nullptr);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->VSSetShader(vs.get(), nullptr, 0);
	context->PSSetShader(ps.get(), nullptr, 0);
	ID3D11ShaderResourceView *views[] = { luma.get(), chroma.get() };
	context->PSSetShaderResources(0, 2, views);
	ID3D11SamplerState *s = sampler.get();
	context->PSSetSamplers(0, 1, &s);
	ID3D11Buffer *cb = colors.get();
	context->PSSetConstantBuffers(0, 1, &cb);
	context->Draw(3, 0);
}

void Renderer::render(const std::function<void(Canvas &)> &ui)
{
	{
		// Released even when drawing fails: the decoder needs this lock to be able to stop.
		struct Guard
		{
			Renderer &r;
			explicit Guard(Renderer &renderer) : r(renderer) { r.lock(); }
			~Guard() { r.unlock(); }
		} guard(*this);
		ID3D11RenderTargetView *rtv = target.get();
		context->OMSetRenderTargets(1, &rtv, nullptr);
		const float black[] = { 0, 0, 0, 1 };
		context->ClearRenderTargetView(target.get(), black);
		if(video_width)
			draw_video();
		if(ui)
		{
			d2d->BeginDraw();
			d2d->SetTransform(D2D1::Matrix3x2F::Scale(width / 1920.0f, height / 1080.0f));
			ui(canvas);
			check_hresult(d2d->EndDraw());
		}
	}
	check_hresult(swapchain->Present(1, 0));
}

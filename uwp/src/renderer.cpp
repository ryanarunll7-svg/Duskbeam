#include "renderer.h"
#include <d3dcompiler.h>
#include <algorithm>

extern "C" {
#include <libavutil/hwcontext_d3d11va.h>
}

using winrt::check_hresult;

static const char shader_source[] = R"(
struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };
V vs_main(uint id : SV_VertexID)
{
	V o;
	o.uv = float2((id << 1) & 2, id & 2);
	o.pos = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1);
	return o;
}
Texture2D<float> luma : register(t0);
Texture2D<float2> chroma : register(t1);
SamplerState smp : register(s0);
float4 ps_main(V i) : SV_Target
{
	// BT.709, limited range
	float y = 1.1644 * (luma.Sample(smp, i.uv) - 0.0627);
	float2 c = chroma.Sample(smp, i.uv) - 0.5019;
	return float4(y + 1.7927 * c.y, y - 0.2132 * c.x - 0.5329 * c.y, y + 2.1124 * c.x, 1);
}
)";

static winrt::com_ptr<ID3DBlob> compile(const char *entry, const char *profile)
{
	winrt::com_ptr<ID3DBlob> code, errors;
	check_hresult(D3DCompile(shader_source, sizeof(shader_source) - 1, nullptr, nullptr, nullptr,
			entry, profile, 0, 0, code.put(), errors.put()));
	return code;
}

void Renderer::init(::IUnknown *core_window, unsigned w, unsigned h)
{
	width = w;
	height = h;
	// Xbox gives "App" type packages only level 10; "Game" type gets 11.
	const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
			D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
	check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
			D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT,
			levels, ARRAYSIZE(levels), D3D11_SDK_VERSION, device.put(), nullptr, context.put()));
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
	check_hresult(factory->CreateSwapChainForCoreWindow(device.get(), core_window, &desc, nullptr, swapchain.put()));

	winrt::com_ptr<ID3D11Texture2D> back;
	check_hresult(swapchain->GetBuffer(0, __uuidof(ID3D11Texture2D), back.put_void()));
	check_hresult(device->CreateRenderTargetView(back.get(), nullptr, target.put()));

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
	check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
			reinterpret_cast<::IUnknown **>(dwrite.put_void())));

	auto v = compile("vs_main", "vs_4_0");
	auto p = compile("ps_main", "ps_4_0");
	check_hresult(device->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(), nullptr, vs.put()));
	check_hresult(device->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(), nullptr, ps.put()));
	D3D11_SAMPLER_DESC sd = {};
	sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sd.MaxLOD = D3D11_FLOAT32_MAX;
	check_hresult(device->CreateSamplerState(&sd, sampler.put()));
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

void Renderer::lock() { if(lock_fn) lock_fn(lock_ctx); }
void Renderer::unlock() { if(unlock_fn) unlock_fn(lock_ctx); }

void Renderer::set_video_frame(AVFrame *frame)
{
	if(!frame || frame->format != AV_PIX_FMT_D3D11)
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
	context->Draw(3, 0);
}

void Renderer::begin()
{
	lock();
	ID3D11RenderTargetView *rtv = target.get();
	context->OMSetRenderTargets(1, &rtv, nullptr);
	const float background[] = { 0.02f, 0.02f, 0.05f, 1.0f };
	context->ClearRenderTargetView(target.get(), background);
	if(video_width)
		draw_video();
	d2d->BeginDraw();
	d2d->SetTransform(D2D1::Matrix3x2F::Scale(width / 1920.0f, height / 1080.0f));
}

void Renderer::text(float x, float y, float size, const std::wstring &s, D2D1_COLOR_F color)
{
	winrt::com_ptr<IDWriteTextFormat> format;
	check_hresult(dwrite->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
			DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", format.put()));
	winrt::com_ptr<ID2D1SolidColorBrush> brush;
	check_hresult(d2d->CreateSolidColorBrush(color, brush.put()));
	d2d->DrawText(s.c_str(), static_cast<UINT32>(s.size()), format.get(),
			D2D1::RectF(x, y, 1840.0f, 1060.0f), brush.get());
}

void Renderer::end()
{
	const HRESULT hr = d2d->EndDraw();
	unlock();
	check_hresult(hr);
	check_hresult(swapchain->Present(1, 0));
}

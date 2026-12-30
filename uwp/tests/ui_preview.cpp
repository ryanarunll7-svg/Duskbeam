// Renders every screen to PNG files on a Windows PC: ui_preview <output folder>
// Built separately from the app, as a normal desktop program, from this file plus src/ui.cpp, src/canvas.cpp,
// src/config.cpp and lib/src/base64.c, linked with d2d1, dwrite, windowscodecs, ole32 and windowsapp.
#include "ui.h"
#include <wincodec.h>
#include <cstdio>

static void save(IWICImagingFactory *wic, IWICBitmap *bitmap, const std::wstring &path)
{
	using winrt::check_hresult;
	winrt::com_ptr<IWICStream> stream;
	check_hresult(wic->CreateStream(stream.put()));
	check_hresult(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE));
	winrt::com_ptr<IWICBitmapEncoder> encoder;
	check_hresult(wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
	check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
	winrt::com_ptr<IWICBitmapFrameEncode> frame;
	check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
	check_hresult(frame->Initialize(nullptr));
	check_hresult(frame->WriteSource(bitmap, nullptr));
	check_hresult(frame->Commit());
	check_hresult(encoder->Commit());
}

int wmain(int argc, wchar_t **argv)
{
	using winrt::check_hresult;
	if(argc != 2)
		return 1;
	winrt::init_apartment();
	auto wic = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
	winrt::com_ptr<ID2D1Factory> d2d;
	check_hresult(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2d.put()));
	winrt::com_ptr<IDWriteFactory> dwrite;
	check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(dwrite.put_void())));

	Config fresh, ready;
	ready.host = "192.168.1.20"; ready.account_id = "AQIDBAUGBwg="; ready.nickname = "PS5-123";
	ready.regist_key = std::string(32, 'a'); ready.rp_key = std::string(32, '0'); ready.show_stats = true;
	Config pairing = ready; pairing.rp_key.clear(); pairing.nickname.clear();

	auto shot = [&](const wchar_t *name, const UiState &state, const Config &config)
	{
		winrt::com_ptr<IWICBitmap> bitmap;
		check_hresult(wic->CreateBitmap(1920, 1080, GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnDemand, bitmap.put()));
		winrt::com_ptr<ID2D1RenderTarget> target;
		check_hresult(d2d->CreateWicBitmapRenderTarget(bitmap.get(), D2D1::RenderTargetProperties(), target.put()));
		Canvas canvas;
		canvas.init(target.get(), dwrite.get());
		target->BeginDraw();
		target->Clear(D2D1::ColorF(0.2f, 0.3f, 0.25f));
		draw_ui(canvas, state, config);
		check_hresult(target->EndDraw());
		save(wic.get(), bitmap.get(), std::wstring(argv[1]) + L"\\" + name + L".png");
	};

	UiState s;
	s.status = "Welcome. Start by finding your console.";
	shot(L"1-first-run", s, fresh);
	s.selected = HOME_FIND; s.busy = true; s.seconds = 1.3; s.status = "Searching...";
	shot(L"2-searching", s, pairing);
	s = {}; s.status = "Paired with PS5-123";
	shot(L"3-home", s, ready);
	s = {}; s.screen = Screen::Settings; s.selected = SET_BITRATE;
	shot(L"4-settings", s, ready);
	s = {}; s.screen = Screen::Edit;
	s.edit = { L"Enter the PIN", L"On the console, open Settings > System > Remote Play > Pair Device.", "12345", 4, 8, false };
	shot(L"5-pin", s, pairing);
	s.edit = { L"Console address", L"The IPv4 address from the console's network settings.", "192.168.100.200", 14, 15, false };
	shot(L"6-address", s, pairing);
	s = {}; s.screen = Screen::Connecting; s.seconds = 0.6; s.status = "This can take a few seconds.";
	shot(L"7-connecting", s, ready);
	s = {}; s.screen = Screen::Stream; s.has_video = true; s.stats = { 14.8, 0.2, 60, 1 };
	shot(L"8-statistics", s, ready);
	std::puts("previews written");
	return 0;
}

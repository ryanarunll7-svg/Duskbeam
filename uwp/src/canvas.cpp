#include "canvas.h"

using winrt::check_hresult;

void Canvas::init(ID2D1RenderTarget *t, IDWriteFactory *factory)
{
	formats.clear();
	solid = nullptr;
	target.copy_from(t);
	dwrite.copy_from(factory);
	check_hresult(target->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1), solid.put()));
}

ID2D1SolidColorBrush *Canvas::brush(D2D1_COLOR_F color)
{
	solid->SetColor(color);
	return solid.get();
}

IDWriteTextFormat *Canvas::format(float size, bool bold)
{
	auto &entry = formats[{ int(size * 4), bold }];
	if(!entry)
	{
		check_hresult(dwrite->CreateTextFormat(L"Segoe UI", nullptr,
				bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
				DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", entry.put()));
		winrt::com_ptr<IDWriteInlineObject> dots;
		check_hresult(dwrite->CreateEllipsisTrimmingSign(entry.get(), dots.put()));
		const DWRITE_TRIMMING trimming = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
		check_hresult(entry->SetTrimming(&trimming, dots.get()));
	}
	return entry.get();
}

static D2D1_ROUNDED_RECT rounded(const D2D1_RECT_F &r, float radius) { return { r, radius, radius }; }

void Canvas::fill(const D2D1_RECT_F &r, float radius, D2D1_COLOR_F color)
{
	target->FillRoundedRectangle(rounded(r, radius), brush(color));
}

void Canvas::stroke(const D2D1_RECT_F &r, float radius, float width, D2D1_COLOR_F color)
{
	target->DrawRoundedRectangle(rounded(r, radius), brush(color), width);
}

void Canvas::fill_gradient(const D2D1_RECT_F &r, float radius, D2D1_COLOR_F from, D2D1_COLOR_F to)
{
	const D2D1_GRADIENT_STOP stops[] = { { 0, from }, { 1, to } };
	winrt::com_ptr<ID2D1GradientStopCollection> collection;
	check_hresult(target->CreateGradientStopCollection(stops, 2, collection.put()));
	winrt::com_ptr<ID2D1LinearGradientBrush> gradient;
	check_hresult(target->CreateLinearGradientBrush(
			D2D1::LinearGradientBrushProperties({ r.left, r.top }, { r.right, r.top }), collection.get(), gradient.put()));
	target->FillRoundedRectangle(rounded(r, radius), gradient.get());
}

void Canvas::glow(float x, float y, float radius, D2D1_COLOR_F color)
{
	const D2D1_GRADIENT_STOP stops[] = { { 0, color }, { 1, { color.r, color.g, color.b, 0 } } };
	winrt::com_ptr<ID2D1GradientStopCollection> collection;
	check_hresult(target->CreateGradientStopCollection(stops, 2, collection.put()));
	winrt::com_ptr<ID2D1RadialGradientBrush> gradient;
	check_hresult(target->CreateRadialGradientBrush(
			D2D1::RadialGradientBrushProperties({ x, y }, { 0, 0 }, radius, radius), collection.get(), gradient.put()));
	target->FillEllipse({ { x, y }, radius, radius }, gradient.get());
}

void Canvas::circle(float x, float y, float radius, D2D1_COLOR_F color)
{
	target->FillEllipse({ { x, y }, radius, radius }, brush(color));
}

void Canvas::ring(float x, float y, float radius, float width, D2D1_COLOR_F color)
{
	target->DrawEllipse({ { x, y }, radius, radius }, brush(color), width);
}

void Canvas::line(float x0, float y0, float x1, float y1, float width, D2D1_COLOR_F color)
{
	target->DrawLine({ x0, y0 }, { x1, y1 }, brush(color), width);
}

void Canvas::text(const D2D1_RECT_F &r, float size, const std::wstring &s, D2D1_COLOR_F color, Align align, bool bold, bool wrap)
{
	IDWriteTextFormat *f = format(size, bold);
	f->SetTextAlignment(align == Align::Left ? DWRITE_TEXT_ALIGNMENT_LEADING
			: align == Align::Center ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_TRAILING);
	f->SetParagraphAlignment(wrap ? DWRITE_PARAGRAPH_ALIGNMENT_NEAR : DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
	f->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
	target->DrawText(s.c_str(), UINT32(s.size()), f, r, brush(color));
}

float Canvas::text_width(float size, const std::wstring &s, bool bold)
{
	IDWriteTextFormat *f = format(size, bold);
	f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
	f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
	winrt::com_ptr<IDWriteTextLayout> layout;
	check_hresult(dwrite->CreateTextLayout(s.c_str(), UINT32(s.size()), f, 4000, 200, layout.put()));
	DWRITE_TEXT_METRICS metrics;
	check_hresult(layout->GetMetrics(&metrics));
	return metrics.widthIncludingTrailingWhitespace;
}

#pragma once
// Small Direct2D drawing helper. Coordinates are in a 1920x1080 virtual canvas.
#include <d2d1_1.h>
#include <dwrite.h>
#include <winrt/base.h>
#include <map>
#include <string>
#include <utility>

enum class Align { Left, Center, Right };

class Canvas
{
public:
	void init(ID2D1RenderTarget *target, IDWriteFactory *factory);

	void fill(const D2D1_RECT_F &r, float radius, D2D1_COLOR_F color);
	void stroke(const D2D1_RECT_F &r, float radius, float width, D2D1_COLOR_F color);
	// Left-to-right colour blend
	void fill_gradient(const D2D1_RECT_F &r, float radius, D2D1_COLOR_F from, D2D1_COLOR_F to);
	void glow(float x, float y, float radius, D2D1_COLOR_F color);
	void circle(float x, float y, float radius, D2D1_COLOR_F color);
	void ring(float x, float y, float radius, float width, D2D1_COLOR_F color);
	void line(float x0, float y0, float x1, float y1, float width, D2D1_COLOR_F color);
	// One line, vertically centred in r and clipped to it with an ellipsis; wrap allows several lines from the top.
	void text(const D2D1_RECT_F &r, float size, const std::wstring &s, D2D1_COLOR_F color,
			Align align = Align::Left, bool bold = false, bool wrap = false);
	float text_width(float size, const std::wstring &s, bool bold = false);

private:
	ID2D1SolidColorBrush *brush(D2D1_COLOR_F color);
	IDWriteTextFormat *format(float size, bool bold);

	winrt::com_ptr<ID2D1RenderTarget> target;
	winrt::com_ptr<IDWriteFactory> dwrite;
	winrt::com_ptr<ID2D1SolidColorBrush> solid;
	std::map<std::pair<int, bool>, winrt::com_ptr<IDWriteTextFormat>> formats;
};

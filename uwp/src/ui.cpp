#include "ui.h"
#include <algorithm>
#include <cmath>
#include <cwchar>

namespace
{
constexpr D2D1_COLOR_F WHITE = { 1, 1, 1, 1 }, SOFT = { 0.72f, 0.76f, 0.84f, 1 }, DIM = { 0.50f, 0.55f, 0.65f, 1 };
constexpr D2D1_COLOR_F CARD = { 0.10f, 0.13f, 0.20f, 1 }, CARD_ON = { 0.15f, 0.20f, 0.31f, 1 }, EDGE = { 1, 1, 1, 0.08f };
constexpr D2D1_COLOR_F BLUE = { 0.09f, 0.38f, 0.92f, 1 }, GREEN = { 0.08f, 0.62f, 0.36f, 1 }, MINT = { 0.30f, 0.86f, 0.56f, 1 };
constexpr D2D1_COLOR_F PAD_GREEN = { 0.36f, 0.78f, 0.30f, 1 }, PAD_RED = { 0.92f, 0.33f, 0.31f, 1 }, PAD_BLUE = { 0.30f, 0.58f, 0.96f, 1 };
constexpr D2D1_COLOR_F AMBER = { 1.0f, 0.74f, 0.28f, 1 };
constexpr float LEFT = 120, RIGHT = 1800;

std::wstring wide(const std::string &s)
{
	std::wstring w(size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
	return w;
}

std::wstring console_name(const Config &c) { return !c.nickname.empty() ? wide(c.nickname) : c.ps4 ? L"PS4" : L"PS5"; }
std::wstring codec_name(const Config &c) { return c.use_hevc() ? L"HEVC" : L"H.264"; }
std::wstring bitrate_name(const Config &c) { return c.bitrate ? std::to_wstring(c.bitrate / 1000) + L" Mbit/s" : L"Automatic"; }

// Enough to recognise the ID without showing it in photos or screenshots.
std::wstring masked(const std::string &id)
{
	return id.empty() ? L"Not set" : id.size() < 6 ? wide(id) : wide(id.substr(0, 2)) + L"\u2022\u2022\u2022\u2022\u2022\u2022" + wide(id.substr(id.size() - 3));
}

void background(Canvas &c)
{
	c.fill({ 0, 0, 1920, 1080 }, 0, { 0.035f, 0.047f, 0.085f, 1 });
	c.glow(1650, 60, 900, { 0.06f, 0.30f, 0.80f, 0.30f });
	c.glow(150, 1100, 800, { 0.05f, 0.55f, 0.32f, 0.20f });
}

// The Duskbeam logo, on the same 132-unit grid as assets/make-logos.ps1: half a sun above a widening beam.
void mark(Canvas &c, float x, float y)
{
	constexpr D2D1_COLOR_F NIGHT = { 0.106f, 0.106f, 0.227f, 1 };
	constexpr float U = 72.0f / 132;
	const auto box = [&](float l, float t, float r, float b) { return D2D1_RECT_F{ x + l * U, y + t * U, x + r * U, y + b * U }; };
	c.fill(box(0, 0, 132, 132), 16, NIGHT);
	c.circle(x + 66 * U, y + 62 * U, 28 * U, { 1.0f, 0.702f, 0.278f, 1 });
	c.fill(box(34, 62, 98, 94), 0, NIGHT); // hides the lower half of the sun
	c.fill(box(38, 70, 94, 77), 3.5f * U, { 1.0f, 0.541f, 0.357f, 1 });
	c.fill(box(30, 83, 102, 90), 3.5f * U, { 0.910f, 0.380f, 0.549f, 1 });
	c.fill(box(22, 96, 110, 103), 3.5f * U, { 0.557f, 0.357f, 0.839f, 1 });
}

void header(Canvas &c, const wchar_t *title, const Config &config)
{
	mark(c, LEFT, 60);
	c.text({ LEFT + 96, 56, 1200, 136 }, 44, title, WHITE, Align::Left, true);
	const bool paired = config.registered();
	const std::wstring label = paired ? console_name(config) + L" paired" : L"No console paired";
	const float width = std::min(520.0f, c.text_width(26, label) + 84);
	c.fill({ RIGHT - width, 68, RIGHT, 124 }, 28, CARD);
	c.circle(RIGHT - width + 32, 96, 8, paired ? MINT : AMBER);
	c.text({ RIGHT - width + 54, 68, RIGHT - 20, 124 }, 26, label, SOFT);
}

struct Hint { wchar_t button; const wchar_t *label; };

void footer(Canvas &c, std::initializer_list<Hint> hints)
{
	float x = LEFT;
	for(const auto &h : hints)
	{
		const D2D1_COLOR_F color = h.button == L'A' ? PAD_GREEN : h.button == L'B' ? PAD_RED : h.button == L'X' ? PAD_BLUE : SOFT;
		c.ring(x + 20, 1004, 19, 3, color);
		c.text({ x, 984, x + 40, 1024 }, 24, std::wstring(1, h.button), color, Align::Center, true);
		c.text({ x + 54, 980, x + 700, 1028 }, 26, h.label, SOFT);
		x += 54 + c.text_width(26, h.label) + 52;
	}
}

void spinner(Canvas &c, float x, float y, float radius, double seconds)
{
	for(int i = 0; i < 8; i++)
	{
		const double angle = i * 3.14159265 / 4;
		const double age = std::fmod(seconds * 8 - i + 800, 8) / 8; // 0 = newest dot
		c.circle(x + float(std::cos(angle)) * radius, y + float(std::sin(angle)) * radius, radius * 0.17f,
				{ 1, 1, 1, float(1.0 - age * 0.85) });
	}
}

void status_bar(Canvas &c, const UiState &s, float y)
{
	if(s.status.empty())
		return;
	c.fill({ LEFT, y, RIGHT, y + 68 }, 16, { 0.07f, 0.09f, 0.15f, 0.9f });
	float x = LEFT + 28;
	if(s.busy) { spinner(c, x + 14, y + 34, 14, s.seconds); x += 52; }
	else { c.fill({ LEFT, y + 16, LEFT + 6, y + 52 }, 3, MINT); }
	c.text({ x, y, RIGHT - 28, y + 68 }, 28, wide(s.status), WHITE);
}

void focus(Canvas &c, const D2D1_RECT_F &r, float radius)
{
	c.stroke({ r.left - 7, r.top - 7, r.right + 7, r.bottom + 7 }, radius + 7, 5, WHITE);
}

// Simple line icons in a 56 px box around x, y
void icon(Canvas &c, int item, float x, float y, D2D1_COLOR_F color)
{
	switch(item)
	{
		case HOME_FIND:
			c.ring(x - 5, y - 5, 17, 5, color);
			c.line(x + 8, y + 8, x + 23, y + 23, 6, color);
			break;
		case HOME_PAIR:
			c.stroke({ x - 27, y - 11, x + 3, y + 11 }, 11, 5, color);
			c.stroke({ x - 3, y - 11, x + 27, y + 11 }, 11, 5, color);
			break;
		case HOME_WAKE:
			c.ring(x, y + 2, 20, 5, color);
			c.fill({ x - 8, y - 26, x + 8, y - 2 }, 0, CARD);
			c.line(x, y - 24, x, y, 5, color);
			break;
		default:
			for(int i = 0; i < 3; i++)
			{
				const float row = y - 17 + i * 17, knob = x + (i == 1 ? 10.0f : -9.0f);
				c.line(x - 24, row, x + 24, row, 4, color);
				c.circle(knob, row, 7, color);
			}
	}
}

void home(Canvas &c, const UiState &s, const Config &config)
{
	header(c, APP_NAME, config);
	const NextStep step = next_step(config);
	const D2D1_RECT_F hero = { LEFT, 184, RIGHT, 520 };
	c.fill_gradient(hero, 28, BLUE, GREEN);
	const std::wstring title = step == NextStep::Connect ? L"Play " + console_name(config)
			: step == NextStep::Find ? L"Find your console" : step == NextStep::Account ? L"Add your account ID" : L"Pair your console";
	const std::wstring detail = step == NextStep::Connect
			? std::to_wstring(config.resolution) + L"p  \u2022  " + std::to_wstring(config.fps) + L" fps  \u2022  " + codec_name(config)
				+ L"  \u2022  " + (config.bitrate ? bitrate_name(config) : L"Automatic bitrate")
			: step == NextStep::Find ? L"Turn the console on and connect it to the same home network."
			: step == NextStep::Account ? L"The 12-character ID for the account you use on the console."
			: L"On the console: Settings > System > Remote Play > Pair Device, then enter the PIN here.";
	c.text({ LEFT + 60, 226, 1500, 326 }, 72, title, WHITE, Align::Left, true);
	c.text({ LEFT + 60, 326, 1560, 380 }, 30, detail, { 1, 1, 1, 0.88f });
	const std::wstring action = step == NextStep::Connect ? L"Connect" : step == NextStep::Find ? L"Search" : step == NextStep::Account ? L"Enter ID" : L"Enter PIN";
	const float button = c.text_width(30, action, true) + 88;
	c.fill({ LEFT + 60, 410, LEFT + 60 + button, 478 }, 34, WHITE);
	c.text({ LEFT + 60, 410, LEFT + 60 + button, 478 }, 30, action, { 0.05f, 0.12f, 0.28f, 1 }, Align::Center, true);
	// Large play triangle inside a ring, or the setup step number
	c.ring(1610, 352, 96, 8, { 1, 1, 1, 0.55f });
	if(step == NextStep::Connect)
		for(int i = 0; i < 44; i++) // a filled triangle made of vertical strokes
			c.line(1584 + i * 1.6f, 352 - 44 + float(i), 1584 + i * 1.6f, 352 + 44 - float(i), 2.4f, WHITE);
	else
		c.text({ 1514, 256, 1706, 448 }, 64, std::to_wstring(int(step) + 1) + L" of 3", WHITE, Align::Center, true);
	if(s.selected == HOME_MAIN)
		focus(c, hero, 28);

	static const struct { const wchar_t *title, *detail; } tiles[] = {
		{ L"Find console", L"Search this network" }, { L"Pair", L"Enter a new PIN" },
		{ L"Wake", L"Start from rest mode" }, { L"Settings", L"Picture and console" },
	};
	const float gap = 28, width = (RIGHT - LEFT - gap * 3) / 4;
	for(int i = 0; i < 4; i++)
	{
		const bool on = s.selected == i + 1;
		const float x = LEFT + i * (width + gap);
		const D2D1_RECT_F r = { x, 560, x + width, 800 };
		c.fill(r, 24, CARD);
		c.stroke(r, 24, 2, EDGE);
		icon(c, i + 1, x + 64, 634, on ? MINT : SOFT);
		c.text({ x + 36, 686, x + width - 20, 734 }, 34, tiles[i].title, WHITE, Align::Left, true);
		c.text({ x + 36, 732, x + width - 20, 772 }, 24, tiles[i].detail, DIM);
		if(on)
			focus(c, r, 24);
	}
	status_bar(c, s, 856);
	if(s.busy) footer(c, { { L'B', L"Cancel" } });
	else footer(c, { { L'A', L"Select" } });
	c.text({ 500, 966, RIGHT, 1002 }, 22, L"While playing: View = touchpad, View + Menu = PS button, View + LB = Create, View + D-pad = swipe", DIM, Align::Right);
	c.text({ 500, 1002, RIGHT, 1038 }, 22, L"Hold View + Menu + LB + RB for one second to disconnect", DIM, Align::Right);
}

void settings(Canvas &c, const UiState &s, const Config &config)
{
	header(c, L"Settings", config);
	struct Row { const wchar_t *label; std::wstring value; const wchar_t *help; bool choice; };
	const Row rows[SET_COUNT] = {
		{ L"Resolution", std::to_wstring(config.resolution) + L"p", L"720p is the most reliable over Wi-Fi. Use 1080p when the picture stays clean at 720p.", true },
		{ L"Frame rate", std::to_wstring(config.fps) + L" fps", L"60 fps feels smoother and more responsive. 30 fps needs less from your network.", true },
		{ L"Video format", codec_name(config), config.hevc_available ? L"HEVC is recommended for PS5: it gives a better picture for the same bitrate. PS4 always uses H.264."
				: L"This Xbox cannot decode HEVC, so H.264 is always used.", config.can_choose_hevc() },
		{ L"Bitrate", bitrate_name(config), L"Automatic suits most networks. Higher looks sharper but needs a strong connection. If the picture breaks up, lower this first.", true },
		{ L"Stream statistics", config.show_stats ? L"On" : L"Off", L"Shows speed, frame rate and lost data in a corner while you play. Useful for finding the best settings.", true },
		{ L"Rest mode on disconnect", config.rest_on_quit ? L"On" : L"Off", L"Puts the console into rest mode when you disconnect.", true },
		{ L"Console type", config.ps4 ? L"PS4" : L"PS5", L"Changing this removes the current pairing, so you would need to pair again.", false },
		{ L"Console address", config.host.empty() ? L"Not set" : wide(config.host), L"Filled in by Find console. You can also type the IP address from the console's network settings.", false },
		{ L"Account ID", masked(config.account_id), L"The 12-character account ID used for pairing. It is hidden here so it does not show in photos.", false },
	};
	for(int i = 0; i < SET_COUNT; i++)
	{
		const bool on = s.selected == i;
		const float y = 172 + i * 84.0f;
		const D2D1_RECT_F r = { LEFT, y, 1240, y + 74 };
		c.fill(r, 16, on ? CARD_ON : CARD);
		c.text({ LEFT + 32, y, 760, y + 74 }, 29, rows[i].label, on ? WHITE : SOFT, Align::Left, on);
		const float edge = rows[i].choice ? 1168.0f : 1208.0f;
		c.text({ 700, y, edge, y + 74 }, 29, rows[i].value, on ? MINT : WHITE, Align::Right, true);
		if(on)
		{
			if(rows[i].choice)
			{
				const float left = edge - c.text_width(29, rows[i].value, true) - 34;
				for(int dir = -1; dir <= 1; dir += 2)
				{
					const float x = dir < 0 ? left : 1200.0f;
					c.line(x - 6.0f * dir, y + 25, x + 6.0f * dir, y + 37, 4, WHITE);
					c.line(x + 6.0f * dir, y + 37, x - 6.0f * dir, y + 49, 4, WHITE);
				}
			}
			c.stroke(r, 16, 4, WHITE);
		}
	}
	const Row &current = rows[std::clamp(s.selected, 0, SET_COUNT - 1)];
	c.fill({ 1290, 172, RIGHT, 918 }, 24, { 0.07f, 0.09f, 0.15f, 1 });
	c.text({ 1334, 206, RIGHT - 40, 262 }, 36, current.label, WHITE, Align::Left, true);
	c.text({ 1334, 284, RIGHT - 40, 700 }, 28, current.help, SOFT, Align::Left, false, true);
	if(!s.status.empty())
		c.text({ 1334, 740, RIGHT - 40, 890 }, 26, wide(s.status), AMBER, Align::Left, false, true);
	if(current.choice) footer(c, { { L'\u2194', L"Change" }, { L'B', L"Back" } });
	else footer(c, { { L'A', s.selected == SET_CONSOLE ? L"Change" : L"Edit" }, { L'B', L"Back" } });
}

void edit(Canvas &c, const EditView &e)
{
	const D2D1_RECT_F panel = { LEFT, 210, RIGHT, 860 };
	c.fill(panel, 32, CARD);
	c.stroke(panel, 32, 2, EDGE);
	c.text({ LEFT + 70, 256, RIGHT - 70, 336 }, 50, e.title, WHITE, Align::Left, true);
	c.text({ LEFT + 70, 336, RIGHT - 70, 420 }, 28, e.help, SOFT, Align::Left, false, true);
	// Long text scrolls so that the cursor stays visible.
	const size_t cells = std::min<size_t>(e.max, 15);
	const size_t first = e.cursor >= cells ? e.cursor - cells + 1 : 0;
	const float gap = 12, width = std::min(108.0f, (RIGHT - LEFT - 140 - gap * (cells - 1)) / cells);
	const float start = 960 - (cells * width + (cells - 1) * gap) / 2;
	for(size_t i = 0; i < cells; i++)
	{
		const size_t at = first + i;
		const bool on = at == e.cursor;
		const float x = start + i * (width + gap);
		const D2D1_RECT_F r = { x, 512, x + width, 652 };
		c.fill(r, 16, on ? BLUE : D2D1_COLOR_F{ 0.05f, 0.07f, 0.12f, 1 });
		if(at < e.value.size())
		{
			const char ch = e.value[at];
			c.text(r, 60, ch == ' ' ? L"\u2423" : std::wstring(1, wchar_t(static_cast<unsigned char>(ch))),
					e.placeholder ? D2D1_COLOR_F{ 1, 1, 1, 0.45f } : WHITE, Align::Center, true);
		}
		if(on)
		{
			c.stroke(r, 16, 4, WHITE);
			const float mid = x + width / 2;
			c.line(mid - 14, 490, mid, 476, 5, WHITE); c.line(mid, 476, mid + 14, 490, 5, WHITE);
			c.line(mid - 14, 674, mid, 688, 5, WHITE); c.line(mid, 688, mid + 14, 674, 5, WHITE);
		}
	}
	c.text({ LEFT + 70, 740, RIGHT - 70, 800 }, 26, L"D-pad up and down changes the character, left and right moves. A USB keyboard also works.", DIM, Align::Center);
	footer(c, { { L'A', L"Save" }, { L'X', L"Delete" }, { L'B', L"Cancel" } });
}

void connecting(Canvas &c, const UiState &s, const Config &config)
{
	spinner(c, 960, 420, 62, s.seconds);
	c.text({ 200, 540, 1720, 620 }, 48, L"Connecting to " + console_name(config), WHITE, Align::Center, true);
	c.text({ 200, 624, 1720, 676 }, 28, wide(s.status), SOFT, Align::Center);
	c.text({ 200, 960, 1720, 1010 }, 26, L"To disconnect at any time, hold View + Menu + LB + RB for one second", DIM, Align::Center);
}

void statistics(Canvas &c, const StreamStats &st)
{
	wchar_t text[128];
	swprintf(text, 128, L"%.1f Mbit/s   %d fps   %.1f%% lost   %d dropped", st.mbps, st.fps, st.loss_percent, st.dropped);
	const float width = c.text_width(24, text) + 76;
	c.fill({ 48, 40, 48 + width, 90 }, 25, { 0, 0, 0, 0.62f });
	c.circle(76, 65, 7, st.loss_percent < 0.5 ? MINT : st.loss_percent < 3 ? AMBER : PAD_RED);
	c.text({ 96, 40, 48 + width, 90 }, 24, text, WHITE);
}
}

NextStep next_step(const Config &config)
{
	if(config.registered() && !config.host.empty()) return NextStep::Connect;
	if(config.host.empty()) return NextStep::Find;
	uint8_t id[8];
	return decode_account_id(config.account_id, id) ? NextStep::Pair : NextStep::Account;
}

void draw_ui(Canvas &c, const UiState &s, const Config &config)
{
	if(s.screen == Screen::Stream && s.has_video)
	{
		if(config.show_stats)
			statistics(c, s.stats);
		return;
	}
	background(c);
	switch(s.screen)
	{
		case Screen::Home: home(c, s, config); break;
		case Screen::Settings: settings(c, s, config); break;
		case Screen::Edit: edit(c, s.edit); break;
		default: connecting(c, s, config); break;
	}
}

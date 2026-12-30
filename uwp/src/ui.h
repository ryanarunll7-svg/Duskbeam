#pragma once
// Draws every screen from plain data, so tests/ui_preview.cpp can render them on a PC.
#include "canvas.h"
#include "config.h"
#include <string>

inline constexpr wchar_t APP_NAME[] = L"Chiaki-ng for Xbox"; // the name shown on screen

enum class Screen { Home, Settings, Edit, Connecting, Stream };

enum HomeItem { HOME_MAIN, HOME_FIND, HOME_PAIR, HOME_WAKE, HOME_SETTINGS, HOME_COUNT };
enum SettingItem
{
	SET_RESOLUTION, SET_FPS, SET_CODEC, SET_BITRATE, SET_STATS, SET_REST, SET_CONSOLE, SET_ADDRESS, SET_ACCOUNT, SET_COUNT
};

// What the big button on the home screen does next.
enum class NextStep { Find, Account, Pair, Connect };
NextStep next_step(const Config &config);

struct EditView
{
	std::wstring title, help;
	std::string value;
	size_t cursor = 0, max = 0;
	bool placeholder = false; // nothing entered yet
};

struct StreamStats
{
	double mbps = 0, loss_percent = 0;
	int fps = 0, dropped = 0; // dropped: frames since the stream started
};

struct UiState
{
	Screen screen = Screen::Home;
	int selected = 0;
	bool busy = false;      // searching or pairing
	bool has_video = false; // Stream only: false until the first picture
	double seconds = 0;     // drives the small animations
	std::string status;
	EditView edit;
	StreamStats stats;
};

void draw_ui(Canvas &canvas, const UiState &state, const Config &config);

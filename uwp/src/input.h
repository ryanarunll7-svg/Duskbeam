#pragma once
#include <chiaki/controller.h>
#include <cstdint>

enum PadButton : uint32_t
{
	PAD_A = 1 << 0, PAD_B = 1 << 1, PAD_X = 1 << 2, PAD_Y = 1 << 3,
	PAD_LEFT = 1 << 4, PAD_RIGHT = 1 << 5, PAD_UP = 1 << 6, PAD_DOWN = 1 << 7,
	PAD_LB = 1 << 8, PAD_RB = 1 << 9, PAD_LS = 1 << 10, PAD_RS = 1 << 11,
	PAD_MENU = 1 << 12, PAD_VIEW = 1 << 13
};

// Platform-neutral gamepad reading; sticks are -1..1 with +y = up (Xbox convention).
struct PadReading
{
	uint32_t buttons = 0;
	float lt = 0, rt = 0, lx = 0, ly = 0, rx = 0, ry = 0;
};

class InputMapper
{
public:
	// Returns the DualSense state to send. quit is set when the disconnect chord was held.
	ChiakiControllerState map(const PadReading &pad, uint64_t now_ms, bool &quit);
	void reset() { *this = InputMapper(); }

private:
	bool view_was_down = false, view_used_in_chord = false;
	uint32_t swipe_direction = 0;
	uint64_t swipe_at = 0;
	int8_t swipe_id = -1, next_touch_id = 0;
	uint64_t view_down_at = 0, tap_until = 0, quit_down_at = 0;
};

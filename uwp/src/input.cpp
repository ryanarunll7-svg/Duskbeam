#include "input.h"
#include <algorithm>
#include <cmath>

static int16_t axis(float v)
{
	v = std::clamp(v, -1.0f, 1.0f);
	if(std::fabs(v) < 0.08f) return 0; // dead zone for stick drift
	return static_cast<int16_t>(std::lround(v * 32767.0f));
}

static uint8_t trigger(float v)
{
	return static_cast<uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

ChiakiControllerState InputMapper::map(const PadReading &pad, uint64_t now_ms, bool &quit)
{
	ChiakiControllerState s;
	chiaki_controller_state_set_idle(&s);
	quit = false;

	const uint32_t quit_chord = PAD_VIEW | PAD_MENU | PAD_LB | PAD_RB;
	if((pad.buttons & quit_chord) == quit_chord)
	{
		if(!quit_down_at) quit_down_at = now_ms;
		quit = now_ms - quit_down_at >= 1000;
		view_was_down = view_used_in_chord = true;
		return s;
	}
	quit_down_at = 0;

	uint32_t b = pad.buttons;
	const bool view = b & PAD_VIEW;
	if(view)
	{
		if(!view_was_down) { view_down_at = now_ms; view_used_in_chord = false; }
		if(b & PAD_MENU) { s.buttons |= CHIAKI_CONTROLLER_BUTTON_PS; view_used_in_chord = true; b &= ~PAD_MENU; }
		if(b & PAD_LB) { s.buttons |= CHIAKI_CONTROLLER_BUTTON_SHARE; view_used_in_chord = true; b &= ~PAD_LB; }
		// View + D-pad: one swipe across the touchpad
		const uint32_t dpad = b & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN);
		if(dpad)
		{
			view_used_in_chord = true;
			if(!swipe_direction)
			{
				swipe_direction = dpad & (~dpad + 1); // one direction at a time
				swipe_at = now_ms;
				swipe_id = next_touch_id;
				next_touch_id = static_cast<int8_t>((next_touch_id + 1) & 0x7f);
			}
			b &= ~dpad;
		}
		if(!view_used_in_chord && now_ms - view_down_at >= 300) s.buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;
	}
	else if(view_was_down && !view_used_in_chord && now_ms - view_down_at < 300)
		tap_until = now_ms + 100;
	view_was_down = view;
	if(swipe_direction)
	{
		const uint64_t elapsed = now_ms - swipe_at;
		if(elapsed <= 200)
		{
			const int travel = static_cast<int>(elapsed); // 0..200
			int x = 960, y = 470; // centre, valid on both DS4 and DualSense pads
			if(swipe_direction == PAD_LEFT) x -= travel * 4;
			if(swipe_direction == PAD_RIGHT) x += travel * 4;
			if(swipe_direction == PAD_UP) y -= travel * 2;
			if(swipe_direction == PAD_DOWN) y += travel * 2;
			s.touches[0].x = static_cast<uint16_t>(x);
			s.touches[0].y = static_cast<uint16_t>(y);
			s.touches[0].id = swipe_id;
		}
		else if(!(pad.buttons & swipe_direction))
			swipe_direction = 0; // wait for release so one press is one swipe
	}
	if(now_ms < tap_until) s.buttons |= CHIAKI_CONTROLLER_BUTTON_TOUCHPAD;

	static const struct { uint32_t pad, ps; } table[] = {
		{ PAD_A, CHIAKI_CONTROLLER_BUTTON_CROSS }, { PAD_B, CHIAKI_CONTROLLER_BUTTON_MOON },
		{ PAD_X, CHIAKI_CONTROLLER_BUTTON_BOX }, { PAD_Y, CHIAKI_CONTROLLER_BUTTON_PYRAMID },
		{ PAD_LEFT, CHIAKI_CONTROLLER_BUTTON_DPAD_LEFT }, { PAD_RIGHT, CHIAKI_CONTROLLER_BUTTON_DPAD_RIGHT },
		{ PAD_UP, CHIAKI_CONTROLLER_BUTTON_DPAD_UP }, { PAD_DOWN, CHIAKI_CONTROLLER_BUTTON_DPAD_DOWN },
		{ PAD_LB, CHIAKI_CONTROLLER_BUTTON_L1 }, { PAD_RB, CHIAKI_CONTROLLER_BUTTON_R1 },
		{ PAD_LS, CHIAKI_CONTROLLER_BUTTON_L3 }, { PAD_RS, CHIAKI_CONTROLLER_BUTTON_R3 },
		{ PAD_MENU, CHIAKI_CONTROLLER_BUTTON_OPTIONS },
	};
	for(const auto &m : table)
		if(b & m.pad) s.buttons |= m.ps;

	s.l2_state = trigger(pad.lt);
	s.r2_state = trigger(pad.rt);
	s.left_x = axis(pad.lx);
	s.left_y = axis(-pad.ly); // PlayStation: +y is down
	s.right_x = axis(pad.rx);
	s.right_y = axis(-pad.ry);
	return s;
}

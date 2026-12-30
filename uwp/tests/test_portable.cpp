#include "config.h"
#include "input.h"
#include <chiaki/common.h>
#include <chiaki/session.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define CHECK(x) do { if(!(x)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); std::exit(1); } } while(0)

int main()
{
	CHECK(chiaki_lib_init() == CHIAKI_ERR_SUCCESS);

	Config c;
	c.host = "192.168.1.20"; c.account_id = "AQIDBAUGBwg="; c.resolution = 720; c.hevc = true;
	c.regist_key = std::string(32, 'a'); c.rp_key = std::string(32, '0');
	Config d = Config::parse("\xef\xbb\xbf" + c.serialize());
	CHECK(d.host == c.host && d.resolution == 720 && d.hevc && d.registered());
	Config old_xbox; old_xbox.hevc_available = false;
	Config ps4; ps4.ps4 = true;
	CHECK(Config().use_hevc() && !old_xbox.use_hevc() && !ps4.use_hevc());
	CHECK(!Config().registered() && Config().hevc && !Config::parse("hevc=0\n").hevc);
	uint8_t id[8];
	CHECK(decode_account_id(c.account_id, id) && id[0] == 1 && id[7] == 8);
	CHECK(!decode_account_id("nonsense", id));

	InputMapper m; bool quit; PadReading p;
	p.buttons = PAD_A; p.ly = 1.0f; p.rt = 1.0f;
	auto s = m.map(p, 1000, quit);
	CHECK(s.buttons == CHIAKI_CONTROLLER_BUTTON_CROSS && s.left_y == -32767 && s.r2_state == 255 && !quit);

	p = PadReading(); p.buttons = PAD_VIEW | PAD_MENU;
	CHECK(m.map(p, 2000, quit).buttons == CHIAKI_CONTROLLER_BUTTON_PS);
	p.buttons = 0;
	CHECK(m.map(p, 2050, quit).buttons == 0); // chord release is not a touchpad tap

	p.buttons = PAD_VIEW; CHECK(m.map(p, 3000, quit).buttons == 0);
	p.buttons = 0; CHECK(m.map(p, 3100, quit).buttons == CHIAKI_CONTROLLER_BUTTON_TOUCHPAD);
	CHECK(m.map(p, 3300, quit).buttons == 0);

	p.buttons = PAD_VIEW | PAD_MENU | PAD_LB | PAD_RB;
	m.map(p, 4000, quit); CHECK(!quit);
	m.map(p, 5000, quit); CHECK(quit);

	m.reset();
	p = PadReading(); p.buttons = PAD_VIEW | PAD_RIGHT;
	s = m.map(p, 6000, quit);
	CHECK(s.buttons == 0 && s.touches[0].id == 0 && s.touches[0].x == 960);
	CHECK(m.map(p, 6200, quit).touches[0].x == 1760);
	CHECK(m.map(p, 6400, quit).touches[0].id == -1); // held: no repeat
	p.buttons = 0; CHECK(m.map(p, 6500, quit).buttons == 0);
	p.buttons = PAD_VIEW | PAD_UP; CHECK(m.map(p, 6600, quit).touches[0].id == 1);

	Config e; e.ps4 = true; e.bitrate = 15000; e.rest_on_quit = true; e.resolution = 540; e.show_stats = true;
	Config f = Config::parse(e.serialize());
	CHECK(f.ps4 && f.bitrate == 15000 && f.rest_on_quit && f.resolution == 540 && f.show_stats);
	CHECK(Config::parse("bitrate=999999\n").bitrate == 0);

	ChiakiConnectVideoProfile v;
	chiaki_connect_video_profile_preset(&v, CHIAKI_VIDEO_RESOLUTION_PRESET_1080p, CHIAKI_VIDEO_FPS_PRESET_60);
	CHECK(v.width == 1920 && v.height == 1080 && v.max_fps == 60);
	std::puts("portable tests passed");
	return 0;
}

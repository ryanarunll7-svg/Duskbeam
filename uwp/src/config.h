#pragma once
#include <cstdint>
#include <string>

struct Config
{
	std::string host;        // PS5 IPv4 address
	std::string account_id;  // base64 PSN account ID (8 bytes decoded)
	std::string regist_key;  // hex, 32 chars; filled by registration
	std::string rp_key;      // hex, 32 chars; filled by registration
	std::string nickname;
	int resolution = 1080;   // 360, 540, 720 or 1080
	int fps = 60;            // 30 or 60
	bool hevc = true;        // better picture for the same bitrate; a PS4 always uses H.264
	bool ps4 = false;
	int bitrate = 0;         // kbit/s, 0 = preset for the resolution
	bool rest_on_quit = false;
	bool show_stats = false; // stream statistics overlay

	bool hevc_available = true; // not saved: false when this Xbox has no HEVC decoder, such as the original Xbox One

	bool can_choose_hevc() const { return hevc_available && !ps4; }
	bool use_hevc() const { return hevc && can_choose_hevc(); }
	bool registered() const;
	std::string serialize() const;
	static Config parse(const std::string &text);
};

std::string to_hex(const uint8_t *data, size_t size);
bool from_hex(const std::string &hex, uint8_t *out, size_t size);
bool decode_account_id(const std::string &b64, uint8_t out[8]);

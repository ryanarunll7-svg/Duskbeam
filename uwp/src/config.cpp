#include "config.h"
#include <chiaki/base64.h>
#include <cstdlib>
#include <cstring>
#include <sstream>

static int nibble(char c)
{
	if(c >= '0' && c <= '9') return c - '0';
	if(c >= 'a' && c <= 'f') return c - 'a' + 10;
	if(c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

std::string to_hex(const uint8_t *data, size_t size)
{
	static const char *digits = "0123456789abcdef";
	std::string s;
	for(size_t i = 0; i < size; i++)
	{
		s += digits[data[i] >> 4];
		s += digits[data[i] & 15];
	}
	return s;
}

bool from_hex(const std::string &hex, uint8_t *out, size_t size)
{
	if(hex.size() != size * 2) return false;
	for(size_t i = 0; i < size; i++)
	{
		int h = nibble(hex[2 * i]), l = nibble(hex[2 * i + 1]);
		if(h < 0 || l < 0) return false;
		out[i] = static_cast<uint8_t>(h << 4 | l);
	}
	return true;
}

bool decode_account_id(const std::string &b64, uint8_t out[8])
{
	uint8_t buf[16];
	size_t size = sizeof(buf);
	if(b64.size() != 12 || chiaki_base64_decode(b64.c_str(), b64.size(), buf, &size) != CHIAKI_ERR_SUCCESS || size != 8)
		return false;
	std::memcpy(out, buf, 8);
	return true;
}

bool Config::registered() const
{
	uint8_t tmp[16];
	return from_hex(regist_key, tmp, 16) && from_hex(rp_key, tmp, 16);
}

std::string Config::serialize() const
{
	std::ostringstream o;
	o << "host=" << host << "\naccount_id=" << account_id << "\nregist_key=" << regist_key
	  << "\nrp_key=" << rp_key << "\nnickname=" << nickname << "\nresolution=" << resolution
	  << "\nfps=" << fps << "\nhevc=" << (hevc ? 1 : 0) << "\nps4=" << (ps4 ? 1 : 0)
	  << "\nbitrate=" << bitrate << "\nrest_on_quit=" << (rest_on_quit ? 1 : 0)
	  << "\nshow_stats=" << (show_stats ? 1 : 0) << "\n";
	return o.str();
}

Config Config::parse(const std::string &text)
{
	Config c;
	std::istringstream in(text);
	std::string line;
	bool first = true;
	while(std::getline(in, line))
	{
		// tolerate a BOM and CRLF from hand-edited files
		if(first && line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3);
		first = false;
		if(!line.empty() && line.back() == '\r') line.pop_back();
		size_t eq = line.find('=');
		if(eq == std::string::npos) continue;
		std::string k = line.substr(0, eq), v = line.substr(eq + 1);
		if(k == "host") c.host = v;
		else if(k == "account_id") c.account_id = v;
		else if(k == "regist_key") c.regist_key = v;
		else if(k == "rp_key") c.rp_key = v;
		else if(k == "nickname") c.nickname = v;
		else if(k == "resolution") c.resolution = v == "360" ? 360 : v == "540" ? 540 : v == "720" ? 720 : 1080;
		else if(k == "fps") c.fps = v == "30" ? 30 : 60;
		else if(k == "hevc") c.hevc = v == "1";
		else if(k == "ps4") c.ps4 = v == "1";
		else if(k == "rest_on_quit") c.rest_on_quit = v == "1";
		else if(k == "show_stats") c.show_stats = v == "1";
		else if(k == "bitrate")
		{
			// hand-edited values outside a sane range fall back to automatic
			const long n = std::strtol(v.c_str(), nullptr, 10);
			c.bitrate = n >= 2000 && n <= 50000 ? static_cast<int>(n) : 0;
		}
	}
	return c;
}

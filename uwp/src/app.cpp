#include "stream.h"
#include "input.h"
#include "startup_log.h"

#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.Graphics.Display.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.Display.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <algorithm>
#include <memory>
#include <thread>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

using namespace winrt;
using namespace winrt::Windows::ApplicationModel;
using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::ApplicationModel::Activation;
using namespace winrt::Windows::Gaming::Input;
using namespace winrt::Windows::UI::Core;

namespace
{
const D2D1_COLOR_F WHITE = { 1, 1, 1, 1 }, GREY = { 0.65f, 0.65f, 0.7f, 1 }, BLUE = { 0.3f, 0.65f, 1, 1 };

enum class Field { None, Host, Account, RegistPin, LoginPin, Keyboard };
enum Item { ITEM_CONNECT, ITEM_FIND, ITEM_HOST, ITEM_ACCOUNT, ITEM_REGISTER, ITEM_WAKE, ITEM_RESOLUTION, ITEM_FPS, ITEM_CODEC, ITEM_CONSOLE, ITEM_BITRATE, ITEM_REST, ITEM_COUNT };

struct Editor
{
	Field field = Field::None;
	std::string value, charset;
	size_t cursor = 0, max = 0;
	bool untouched_empty = false; // the single character is only a placeholder
	bool typing = false;          // a USB keyboard has been used in this field

	void open(Field f, const std::string &v, const std::string &chars, size_t max_size)
	{
		field = f; charset = chars; max = max_size;
		untouched_empty = v.empty();
		typing = false;
		value = v.empty() ? chars.substr(0, 1) : v;
		cursor = value.size() - 1;
	}
	std::string result() const { return untouched_empty ? std::string() : value; }
	void cycle(int step)
	{
		untouched_empty = false;
		const size_t n = charset.size();
		size_t i = charset.find(value[cursor]);
		if(i == std::string::npos) i = 0;
		value[cursor] = charset[(i + n + step) % n];
	}
	void right()
	{
		untouched_empty = false;
		if(cursor + 1 < value.size()) cursor++;
		else if(value.size() < max) { value += value.back(); cursor++; }
	}
	void erase()
	{
		if(value.size() > 1) { value.erase(cursor, 1); cursor = std::min(cursor, value.size() - 1); }
		else value[0] = charset[0];
	}
};

PadReading read_pad(const Gamepad &pad)
{
	PadReading out;
	if(!pad)
		return out;
	const GamepadReading r = pad.GetCurrentReading();
	static const struct { GamepadButtons from; PadButton to; } table[] = {
		{ GamepadButtons::A, PAD_A }, { GamepadButtons::B, PAD_B }, { GamepadButtons::X, PAD_X }, { GamepadButtons::Y, PAD_Y },
		{ GamepadButtons::DPadLeft, PAD_LEFT }, { GamepadButtons::DPadRight, PAD_RIGHT },
		{ GamepadButtons::DPadUp, PAD_UP }, { GamepadButtons::DPadDown, PAD_DOWN },
		{ GamepadButtons::LeftShoulder, PAD_LB }, { GamepadButtons::RightShoulder, PAD_RB },
		{ GamepadButtons::LeftThumbstick, PAD_LS }, { GamepadButtons::RightThumbstick, PAD_RS },
		{ GamepadButtons::Menu, PAD_MENU }, { GamepadButtons::View, PAD_VIEW },
	};
	for(const auto &m : table)
		if((r.Buttons & m.from) == m.from) out.buttons |= m.to;
	out.lt = float(r.LeftTrigger); out.rt = float(r.RightTrigger);
	out.lx = float(r.LeftThumbstickX); out.ly = float(r.LeftThumbstickY);
	out.rx = float(r.RightThumbstickX); out.ry = float(r.RightThumbstickY);
	return out;
}
}

struct App : implements<App, IFrameworkViewSource, IFrameworkView>
{
	IFrameworkView CreateView() { return *this; }

	void Initialize(CoreApplicationView const &view)
	{
		startup_log::mark("Initialize");
		view.Activated([](CoreApplicationView const &, IActivatedEventArgs const &) { CoreWindow::GetForCurrentThread().Activate(); });
		CoreApplication::Suspending([this](auto &&, SuspendingEventArgs const &args)
		{
			auto deferral = args.SuspendingOperation().GetDeferral();
			leave_stream("Stopped because the app was suspended.");
			console.cancel();
			if(renderer) renderer->trim();
			deferral.Complete();
		});
	}

	void SetWindow(CoreWindow const &window)
	{
		startup_log::mark("SetWindow");
		window.VisibilityChanged([this](auto &&, VisibilityChangedEventArgs const &args) { visible = args.Visible(); });
		window.Closed([this](auto &&, auto &&) { closed = true; });
		window.CharacterReceived([this](auto &&, CharacterReceivedEventArgs const &args) { typed(args.KeyCode()); });
		// B must not navigate out of the app
		SystemNavigationManager::GetForCurrentView().BackRequested([](auto &&, BackRequestedEventArgs const &args) { args.Handled(true); });
	}

	void Load(hstring const &) {}
	void Uninitialize() {}

	void Run() { startup_log::phase("Run", [this] { run(); }); }

private:
	void run()
	{
		CoreWindow window = CoreWindow::GetForCurrentThread();
		window.Activate();
		// use the whole TV rather than the inset "safe area"
		Windows::UI::ViewManagement::ApplicationView::GetForCurrentView().SetDesiredBoundsMode(
				Windows::UI::ViewManagement::ApplicationViewBoundsMode::UseCoreWindow);
		const float dpi = Windows::Graphics::Display::DisplayInformation::GetForCurrentView().LogicalDpi() / 96.0f;
		const unsigned width = unsigned(window.Bounds().Width * dpi + 0.5f), height = unsigned(window.Bounds().Height * dpi + 0.5f);
		auto create_renderer = [&]
		{
			renderer.reset(); // the old swap chain must be gone first
			renderer = std::make_unique<Renderer>();
			renderer->init(static_cast<::IUnknown *>(winrt::get_unknown(window)), width, height);
		};
		startup_log::mark(("window " + std::to_string(width) + "x" + std::to_string(height)).c_str());
		startup_log::phase("create renderer", create_renderer);

		startup_log::mark("open settings and log");
		folder = std::filesystem::path(Windows::Storage::ApplicationData::Current().LocalFolder().Path().c_str());
		log_file.open(folder / "chiaki-xbox.log", std::ios::trunc);
		chiaki_log_init(&log, CHIAKI_LOG_ALL & ~(CHIAKI_LOG_VERBOSE | CHIAKI_LOG_DEBUG), write_log, this);
		if(chiaki_lib_init() != CHIAKI_ERR_SUCCESS)
			status = "Library initialisation failed.";
		load();
		startup_log::mark("first frame");

		bool started = false;
		while(!closed)
		{
			window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
			try
			{
				frame();
				failures = 0;
				if(!started) { startup_log::mark("running"); started = true; }
			}
			catch(winrt::hresult_error const &e)
			{
				char code[16];
				snprintf(code, sizeof(code), "0x%08X ", static_cast<unsigned>(e.code().value));
				const std::string error = code + winrt::to_string(e.message());
				startup_log::mark(("frame failed: " + error).c_str());
				write_log(CHIAKI_LOG_ERROR, error.c_str(), this);
				if(++failures > 3)
					throw; // not recoverable; let Windows close the app
				leave_stream("Graphics error. The stream was stopped.");
				create_renderer();
			}
		}
		stream.stop();
		console.cancel();
	}

	static void write_log(ChiakiLogLevel level, const char *message, void *user)
	{
		auto *self = static_cast<App *>(user);
		std::lock_guard<std::mutex> guard(self->log_mutex);
		self->log_file << chiaki_log_level_char(level) << ' ' << message << std::endl;
	}

	void load()
	{
		std::ifstream in(folder / "chiaki.ini", std::ios::binary);
		if(in)
			config = Config::parse(std::string(std::istreambuf_iterator<char>(in), {}));
	}

	void save()
	{
		std::ofstream out(folder / "chiaki.ini", std::ios::binary | std::ios::trunc);
		out << config.serialize();
		if(!out)
			status = "Could not save settings.";
	}

	void frame()
	{
		auto pads = Gamepad::Gamepads();
		Gamepad pad = pads.Size() ? pads.GetAt(0) : Gamepad{ nullptr };
		const PadReading reading = read_pad(pad);
		const uint32_t pressed = reading.buttons & ~previous;
		previous = reading.buttons;

		const std::string result = console.poll(config);
		if(!result.empty()) { status = result; save(); }

		if(stream.active())
		{
			if(stream.quit)
				leave_stream(stream.quit_message());
			else if(stream.pin_requested && editor.field != Field::LoginPin)
				editor.open(Field::LoginPin, "", "0123456789", 4);
			else if(stream.keyboard_opened.exchange(false))
			{
				std::string text = stream.keyboard_initial_text();
				// the editor works on single bytes, so do not mangle other scripts
				if(std::any_of(text.begin(), text.end(), [](char c) { return c < 32 || c > 126; }))
					text.clear();
				std::string chars = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ";
				chars += "!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~";
				editor.open(Field::Keyboard, text, chars, 128);
			}
			if(stream.keyboard_closed.exchange(false) && editor.field == Field::Keyboard)
				editor.field = Field::None;
		}

		if(editor.field != Field::None)
		{
			if(stream.active())
			{
				// never leave buttons stuck down on the console while typing
				ChiakiControllerState idle;
				chiaki_controller_state_set_idle(&idle);
				stream.send(idle);
				wait_release = true;
				mapper.reset();
			}
			edit(pressed);
		}
		else if(stream.active() && wait_release)
			wait_release = reading.buttons != 0;
		else if(stream.active())
		{
			bool quit = false;
			const uint64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
					std::chrono::steady_clock::now().time_since_epoch()).count();
			ChiakiControllerState state = mapper.map(reading, now, quit);
			if(quit)
			{
				if(config.rest_on_quit)
					stream.rest_console();
				leave_stream("Disconnected.");
			}
			else
				stream.send(state);
		}
		else
			menu(pressed);

		if(pad)
		{
			GamepadVibration vibration{};
			if(stream.active())
			{
				vibration.LeftMotor = stream.rumble_left / 255.0;
				vibration.RightMotor = stream.rumble_right / 255.0;
			}
			pad.Vibration(vibration);
		}

		if(!visible)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(16)); // no vsync to pace us
			return;
		}
		stream.update_video(*renderer);
		draw();
	}

	void leave_stream(const std::string &why)
	{
		if(!stream.active())
			return;
		stream.stop();
		renderer->clear_video();
		mapper.reset();
		if(editor.field == Field::LoginPin || editor.field == Field::Keyboard)
			editor.field = Field::None;
		wait_release = false;
		status = why;
		if(keep_awake_held) { keep_awake.RequestRelease(); keep_awake_held = false; }
	}

	void menu(uint32_t pressed)
	{
		if(console.busy())
		{
			if(pressed & PAD_B) { console.cancel(); status = "Cancelled."; }
			return;
		}
		if(pressed & PAD_UP) selected = (selected + ITEM_COUNT - 1) % ITEM_COUNT;
		if(pressed & PAD_DOWN) selected = (selected + 1) % ITEM_COUNT;
		if(!(pressed & PAD_A))
			return;
		switch(selected)
		{
			case ITEM_CONNECT:
			{
				std::string error;
				status = "Connecting...";
				mapper.reset();
				if(!stream.start(config, *renderer, &log, error))
					status = error;
				else if(!keep_awake_held) { if(!keep_awake) keep_awake = {}; keep_awake.RequestActive(); keep_awake_held = true; }
				break;
			}
			case ITEM_FIND:
				status = console.discover(&log) ? "Searching... (B cancels)" : "Network search failed.";
				break;
			case ITEM_HOST:
				editor.open(Field::Host, config.host, "0123456789.", 15);
				break;
			case ITEM_ACCOUNT:
				editor.open(Field::Account, config.account_id,
						"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=", 12);
				break;
			case ITEM_REGISTER:
			{
				uint8_t id[8];
				if(config.host.empty() || !decode_account_id(config.account_id, id))
					status = "Set the address and a 12-character account ID first.";
				else
					editor.open(Field::RegistPin, "", "0123456789", 8);
				break;
			}
			case ITEM_WAKE:
				status = console.wake(config, &log) ? "Wake-up sent." : "Register first.";
				break;
			case ITEM_RESOLUTION:
				config.resolution = config.resolution == 1080 ? 720 : config.resolution == 720 ? 540 : config.resolution == 540 ? 360 : 1080;
				save();
				break;
			case ITEM_CONSOLE:
				config.ps4 = !config.ps4;
				config.regist_key.clear(); config.rp_key.clear(); config.nickname.clear();
				status = "Console type changed. Register again.";
				save();
				break;
			case ITEM_BITRATE:
			{
				static const int rates[] = { 0, 5000, 10000, 15000, 25000, 30000 };
				const auto at = std::find(std::begin(rates), std::end(rates), config.bitrate);
				config.bitrate = at == std::end(rates) || at + 1 == std::end(rates) ? 0 : at[1];
				save();
				break;
			}
			case ITEM_REST: config.rest_on_quit = !config.rest_on_quit; save(); break;
			case ITEM_FPS: config.fps = config.fps == 60 ? 30 : 60; save(); break;
			case ITEM_CODEC: config.hevc = !config.hevc; save(); break;
			default: break;
		}
	}

	void edit(uint32_t pressed)
	{
		if(pressed & PAD_UP) editor.cycle(1);
		if(pressed & PAD_DOWN) editor.cycle(-1);
		if(pressed & PAD_LEFT && editor.cursor) editor.cursor--;
		if(pressed & PAD_RIGHT) editor.right();
		if(pressed & PAD_X) editor.erase();
		if(pressed & PAD_A) accept();
		else if(pressed & PAD_B) cancel_edit();
	}

	// USB keyboard support for the editor
	void typed(uint32_t code)
	{
		if(editor.field == Field::None)
			return;
		if(code == 13) accept();
		else if(code == 27) cancel_edit();
		else if(code == 8) editor.erase();
		else if(code >= 32 && code < 127 && editor.charset.find(char(code)) != std::string::npos)
		{
			// The first key replaces the old value, except in the console's own text box.
			if(editor.untouched_empty || (!editor.typing && editor.field != Field::Keyboard))
				editor.value.assign(1, char(code));
			else if(editor.value.size() < editor.max)
				editor.value += char(code);
			editor.untouched_empty = false;
			editor.typing = true;
			editor.cursor = editor.value.size() - 1;
		}
	}

	void cancel_edit()
	{
		if(editor.field == Field::Keyboard)
			stream.keyboard_reject();
		if(editor.field == Field::LoginPin)
			leave_stream("Login cancelled.");
		editor.field = Field::None;
	}

	void accept()
	{
		const Field field = editor.field;
		editor.field = Field::None;
		switch(field)
		{
			case Field::Host: config.host = editor.value; save(); break;
			case Field::Account: config.account_id = editor.value; save(); break;
			case Field::RegistPin:
				if(editor.value.size() != 8)
					status = "The PIN has 8 digits.";
				else
					status = console.regist(config, uint32_t(std::stoul(editor.value)), &log)
							? "Registering... (B cancels)" : "Could not start registration.";
				break;
			case Field::LoginPin: stream.send_login_pin(editor.value); break;
			case Field::Keyboard: stream.keyboard_submit(editor.result()); break;
			default: break;
		}
	}

	static std::wstring wide(const std::string &s) { return std::wstring(to_hstring(s)); }

	void draw()
	{
		renderer->begin();
		if(editor.field != Field::None)
		{
			const wchar_t *title = editor.field == Field::Host ? L"Console IP address"
					: editor.field == Field::Account ? L"PSN account ID (base64)"
					: editor.field == Field::RegistPin ? L"8-digit PIN shown on the console"
					: editor.field == Field::Keyboard ? L"Console keyboard" : L"Console login passcode";
			renderer->text(160, 260, 48, title, WHITE);
			std::string shown = editor.value;
			shown.insert(editor.cursor + 1, "]");
			shown.insert(editor.cursor, "[");
			renderer->text(160, 380, shown.size() > 30 ? 36.0f : 72.0f, wide(shown), BLUE);
			renderer->text(160, 560, 30, L"D-pad up/down: change   left/right: move or add   X: delete   A: save   B: cancel", GREY);
		}
		else if(!stream.active())
		{
			renderer->text(160, 80, 56, L"Chiaki-ng for Xbox", WHITE);
			const std::string items[ITEM_COUNT] = {
				"Connect", "Find console on this network",
				"Address: " + config.host, "Account ID: " + config.account_id,
				config.registered() ? "Register again (registered: " + config.nickname + ")" : "Register",
				"Wake console", "Resolution: " + std::to_string(config.resolution) + "p",
				"Frame rate: " + std::to_string(config.fps), std::string("Codec: ") + (config.ps4 ? "H.264 (PS4)" : config.hevc ? "HEVC" : "H.264"),
				std::string("Console: ") + (config.ps4 ? "PS4" : "PS5"),
				"Bitrate: " + (config.bitrate ? std::to_string(config.bitrate / 1000) + " Mbit/s" : std::string("automatic")),
				std::string("Rest mode on disconnect: ") + (config.rest_on_quit ? "on" : "off"),
			};
			for(int i = 0; i < ITEM_COUNT; i++)
				renderer->text(160, 170.0f + i * 55, 34, wide((i == selected ? "> " : "   ") + items[i]), i == selected ? BLUE : WHITE);
			renderer->text(160, 870, 32, wide(status), GREY);
			renderer->text(160, 960, 24, L"In a stream: View = touchpad, View+D-pad = swipe, View+Menu = PS, View+LB = Create, hold View+Menu+LB+RB to disconnect", GREY);
		}
		else if(!renderer->has_video())
			renderer->text(160, 500, 48, stream.connected ? L"Connected, waiting for video..." : L"Connecting...", WHITE);
		renderer->end();
	}

	std::unique_ptr<Renderer> renderer;
	Stream stream;
	Console console;
	InputMapper mapper;
	Editor editor;
	Config config;
	ChiakiLog log{};
	std::filesystem::path folder;
	std::ofstream log_file;
	std::mutex log_mutex;
	std::string status = "Start with: Find console, set Account ID, then Register.";
	Windows::System::Display::DisplayRequest keep_awake{ nullptr }; // created on first use, once there is a window
	bool keep_awake_held = false, closed = false, visible = true, wait_release = false;
	int failures = 0;
	uint32_t previous = 0;
	int selected = 0;
};

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	init_apartment();
	startup_log::open(std::wstring(Windows::Storage::ApplicationData::Current().LocalFolder().Path()));
	startup_log::mark("started, build " __DATE__ " " __TIME__);
	startup_log::phase("CoreApplication::Run", [] { CoreApplication::Run(make<App>()); });
	return 0;
}

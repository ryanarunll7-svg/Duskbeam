#include "stream.h"
#include "input.h"
#include "startup_log.h"
#include "ui.h"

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
#include <cmath>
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
enum class Field { None, Host, Account, RegistPin, LoginPin, Keyboard };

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

constexpr uint32_t DIRECTIONS = PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN;

// Menu directions from the D-pad or left stick, repeating while held.
class Navigator
{
public:
	uint32_t update(const PadReading &pad, uint64_t now)
	{
		uint32_t held = pad.buttons & DIRECTIONS;
		if(!held && std::max(std::abs(pad.lx), std::abs(pad.ly)) > 0.6f)
			held = std::abs(pad.lx) > std::abs(pad.ly) ? (pad.lx > 0 ? PAD_RIGHT : PAD_LEFT) : (pad.ly > 0 ? PAD_UP : PAD_DOWN);
		const bool changed = held != last;
		last = held;
		if(!held || (!changed && now < repeat_at))
			return 0;
		repeat_at = now + (changed ? 400 : 90);
		return held;
	}

private:
	uint32_t last = 0;
	uint64_t repeat_at = 0;
};

// The entry before or after current, wrapping around
template<size_t N> int neighbour(const int (&values)[N], int current, int step)
{
	const auto at = std::find(std::begin(values), std::end(values), current);
	if(at == std::end(values))
		return values[0];
	return values[(size_t(at - std::begin(values)) + N + step) % N];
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
		config.hevc_available = renderer->can_decode_hevc();
		if(!config.hevc_available)
			CHIAKI_LOGI(&log, "This Xbox has no HEVC decoder; using H.264");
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
		const uint64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
				std::chrono::steady_clock::now().time_since_epoch()).count();
		const uint32_t pressed = (reading.buttons & ~previous & ~DIRECTIONS) | navigator.update(reading, now);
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
		draw(now / 1000.0);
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
		}
		else if(in_settings)
			settings_menu(pressed);
		else
			home_menu(pressed);
	}

	void home_menu(uint32_t pressed)
	{
		if(pressed & PAD_UP && selected != HOME_MAIN) { tile = selected; selected = HOME_MAIN; }
		else if(pressed & PAD_DOWN && selected == HOME_MAIN) selected = tile;
		else if(pressed & PAD_LEFT && selected > HOME_FIND) selected--;
		else if(pressed & PAD_RIGHT && selected != HOME_MAIN && selected < HOME_SETTINGS) selected++;
		if(!(pressed & PAD_A))
			return;
		switch(selected)
		{
			case HOME_MAIN:
				switch(next_step(config))
				{
					case NextStep::Find: find(); break;
					case NextStep::Account: edit_account(); break;
					case NextStep::Pair: pair(); break;
					case NextStep::Connect: connect(); break;
				}
				break;
			case HOME_FIND: find(); break;
			case HOME_PAIR: pair(); break;
			case HOME_WAKE:
				status = !config.registered() ? "Pair your console first."
						: console.wake(config, &log) ? "Wake-up sent. Give the console a few seconds, then connect." : "Could not send the wake-up.";
				break;
			case HOME_SETTINGS: in_settings = true; status.clear(); break;
			default: break;
		}
	}

	void settings_menu(uint32_t pressed)
	{
		if(pressed & PAD_B) { in_settings = false; status.clear(); return; }
		if(pressed & PAD_UP) setting = (setting + SET_COUNT - 1) % SET_COUNT;
		if(pressed & PAD_DOWN) setting = (setting + 1) % SET_COUNT;
		if(pressed & (PAD_UP | PAD_DOWN)) status.clear();
		if(setting == SET_ADDRESS || setting == SET_ACCOUNT)
		{
			if(!(pressed & PAD_A)) return;
			if(setting == SET_ACCOUNT) edit_account();
			else editor.open(Field::Host, config.host, "0123456789.", 15);
			return;
		}
		// The console type removes the pairing, so it only changes with A.
		if(!(pressed & (setting == SET_CONSOLE ? PAD_A : PAD_A | PAD_LEFT | PAD_RIGHT)))
			return;
		const int step = pressed & PAD_LEFT ? -1 : 1;
		static const int resolutions[] = { 360, 540, 720, 1080 };
		static const int rates[] = { 0, 5000, 8000, 10000, 15000, 20000, 25000, 30000 };
		switch(setting)
		{
			case SET_RESOLUTION: config.resolution = neighbour(resolutions, config.resolution, step); break;
			case SET_FPS: config.fps = config.fps == 60 ? 30 : 60; break;
			case SET_CODEC: if(config.can_choose_hevc()) config.hevc = !config.hevc; break;
			case SET_BITRATE: config.bitrate = neighbour(rates, config.bitrate, step); break;
			case SET_STATS: config.show_stats = !config.show_stats; break;
			case SET_REST: config.rest_on_quit = !config.rest_on_quit; break;
			case SET_CONSOLE:
				config.ps4 = !config.ps4;
				config.regist_key.clear(); config.rp_key.clear(); config.nickname.clear();
				status = "Console type changed. Pair again from the home screen.";
				break;
			default: break;
		}
		save();
	}

	void connect()
	{
		std::string error;
		mapper.reset();
		if(!stream.start(config, *renderer, &log, error))
		{
			status = error;
			return;
		}
		status = "This can take a few seconds.";
		wait_release = true; // the button that chose Connect is not meant for the game
		if(!keep_awake_held) { if(!keep_awake) keep_awake = {}; keep_awake.RequestActive(); keep_awake_held = true; }
	}

	void find() { status = console.discover(&log) ? "Searching your network..." : "The network search could not start."; }

	void edit_account()
	{
		editor.open(Field::Account, config.account_id,
				"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=", 12);
	}

	void pair()
	{
		uint8_t id[8];
		if(config.host.empty())
			status = "Find your console first.";
		else if(!decode_account_id(config.account_id, id))
			status = "Add your 12-character account ID in Settings first.";
		else
			editor.open(Field::RegistPin, "", "0123456789", 8);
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
			case Field::Host: config.host = editor.result(); save(); break;
			case Field::Account:
			{
				uint8_t id[8];
				config.account_id = editor.result();
				status = decode_account_id(config.account_id, id) ? "Account ID saved." : "That does not look like a 12-character account ID.";
				save();
				break;
			}
			case Field::RegistPin:
				if(editor.value.size() != 8)
					status = "The PIN has 8 digits.";
				else
					status = console.regist(config, uint32_t(std::stoul(editor.value)), &log)
							? "Pairing..." : "Pairing could not start.";
				break;
			case Field::LoginPin: stream.send_login_pin(editor.value); break;
			case Field::Keyboard: stream.keyboard_submit(editor.result()); break;
			default: break;
		}
	}

	void draw(double seconds)
	{
		UiState ui;
		ui.seconds = seconds;
		ui.status = status;
		ui.busy = console.busy();
		if(editor.field != Field::None)
		{
			ui.screen = Screen::Edit;
			ui.edit.value = editor.value;
			ui.edit.cursor = editor.cursor;
			ui.edit.max = editor.max;
			ui.edit.placeholder = editor.untouched_empty;
			switch(editor.field)
			{
				case Field::Host:
					ui.edit.title = L"Console address"; ui.edit.help = L"The IPv4 address from the console's network settings."; break;
				case Field::Account:
					ui.edit.title = L"Account ID"; ui.edit.help = L"The 12-character ID for the account you use on the console. Capital letters matter."; break;
				case Field::RegistPin:
					ui.edit.title = L"Enter the PIN"; ui.edit.help = L"On the console, open Settings > System > Remote Play > Pair Device."; break;
				case Field::Keyboard:
					ui.edit.title = L"Console keyboard"; ui.edit.help = L"The console is asking for text."; break;
				default:
					ui.edit.title = L"Login passcode"; ui.edit.help = L"The console is asking for your 4-digit passcode."; break;
			}
		}
		else if(stream.active())
		{
			ui.has_video = renderer->has_video();
			ui.screen = ui.has_video ? Screen::Stream : Screen::Connecting;
			ui.stats = { stream.mbps, stream.loss_percent, stream.shown_fps, stream.dropped };
			if(stream.connected)
				ui.status = "Connected. Waiting for the picture...";
			if(ui.has_video && !config.show_stats)
			{
				renderer->render(nullptr); // nothing on top of the game
				return;
			}
		}
		else
		{
			ui.screen = in_settings ? Screen::Settings : Screen::Home;
			ui.selected = in_settings ? setting : selected;
		}
		renderer->render([&](Canvas &canvas) { draw_ui(canvas, ui, config); });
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
	std::string status = "Welcome.";
	Windows::System::Display::DisplayRequest keep_awake{ nullptr }; // created on first use, once there is a window
	bool keep_awake_held = false, closed = false, visible = true, wait_release = false;
	int failures = 0;
	uint32_t previous = 0;
	Navigator navigator;
	bool in_settings = false;
	int selected = HOME_MAIN, tile = HOME_FIND, setting = 0;
};

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
	init_apartment();
	startup_log::open(std::wstring(Windows::Storage::ApplicationData::Current().LocalFolder().Path()));
	startup_log::mark("started, build " __DATE__ " " __TIME__);
	startup_log::phase("CoreApplication::Run", [] { CoreApplication::Run(make<App>()); });
	return 0;
}

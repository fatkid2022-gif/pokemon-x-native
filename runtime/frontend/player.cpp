// A game on the runtime, in a window: both screens for now (the ports put
// their own layout on top, Solstice its single screen), the keyboard, a
// gamepad, and the mouse (or the right stick as a pointer, R3 to touch) on
// the bottom screen as the stylus. Sound through
// SDL3.
//
//   player [--config <file>] [--setup]
//   player <exheader.bin> <code.bin> <recompiled library> <game .3ds> <update .cia> <user folder>
//
// The settings live in config.toml (%APPDATA%\runtime by default): the
// launcher asks for the game's files when they are missing or with --setup,
// and F1 opens the overlay over the game for the rest (video, audio,
// controls). F11 switches fullscreen. RUNTIME_STATS prints a line a second
// on where the time went.
//
// The game runs on a thread of its own and the GPU on another (AsyncGpu);
// this one shows the frames the GPU hands over, one a vertical blank.

#include "port_ui.h"
#include "input.h"
#include "layouts.h"
#include "scenes.h"
#include "settings.h"
#include "speed.h"
#include "touch.h"
#include "ui.h"

#include "runtime/decomp.h"
#include "runtime/dump.h"
#include "runtime/texture_pack.h"
#include "runtime/async_gpu.h"
#include "runtime/fs.h"
#include "runtime/pica.h"
#include "runtime/vulkan_presenter.h"
#include "runtime/vulkan_renderer.h"
#include "runtime/loader.h"
#include "runtime/services.h"
#include "runtime/session.h"
#include "runtime/system.h"

#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <imgui_impl_vulkan.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <set>
#include <string_view>
#include <thread>

using namespace runtime;

namespace {

// a phone has no windows: the whole screen always, Android's bars hidden
#ifdef __ANDROID__
constexpr bool ON_PHONE = true;
#else
constexpr bool ON_PHONE = false;
#endif

// where Azahar keeps its user folder, which holds load/textures: a user\
// beside its program is not known here, its own place for its data is
std::vector<std::filesystem::path> azahar_folders() {
    std::vector<std::filesystem::path> out;
    auto var = [](const char *name) -> std::filesystem::path {
        const char *v = SDL_getenv(name);
        return v && *v ? frontend::path_of(v) : std::filesystem::path();
    };
#ifdef _WIN32
    if (auto appdata = var("APPDATA"); !appdata.empty()) out.push_back(appdata / "Azahar");
#elif defined(__APPLE__)
    if (auto home = var("HOME"); !home.empty()) out.push_back(home / "Library/Application Support/Azahar");
#else
    if (auto data = var("XDG_DATA_HOME"); !data.empty()) out.push_back(data / "azahar-emu");
    else if (auto home = var("HOME"); !home.empty()) out.push_back(home / ".local/share/azahar-emu");
#endif
    return out;
}

} // namespace
using frontend::Settings;


namespace {

// the top screen's width shown, at its height of 240
float top_width(const Settings &s) {
    return s.video.aspect == "16:9" ? 240.0f * 16 / 9 : s.video.aspect == "21:9" ? 240.0f * 21 / 9 : 400.0f;
}

// the pictures a vertical blank shows (VulkanRenderer::between): one, or
// with the display's rate as many as its refreshes in a blank, rounded
// (two at 120 and 144 Hz, three at 165 and 180)
int between_parts(const Settings &s, SDL_Window *window) {
    if (!s.video.between) return 0;
    if (!s.video.between_display) return 1;
    const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    float hz = mode && mode->refresh_rate > 0 ? mode->refresh_rate : 60.0f;
    return std::clamp(int(std::lround(hz / 60.0f)), 1, 4);
}

// from one layout to another: each screen moves and grows from where it
// was to where it goes, the same kind of placement paired (a screen, a
// blurred fill); one new comes in from a little below, one gone fades out
class Transition {
public:
    static constexpr float SECONDS = 0.3f;

    // view, in the window's pixels (in_window), as layout shows it now: on
    // another layout than the last, a transition from what was shown starts
    void apply(VulkanPresenter::View &view, const std::string &layout) {
        using Placement = VulkanPresenter::Placement;
        auto now = std::chrono::steady_clock::now();
        if (layout != layout_) {
            if (!layout_.empty()) from_ = shown_, start_ = now, running_ = true;
            layout_ = layout;
        }
        if (running_) {
            float t = std::chrono::duration<float>(now - start_).count() / SECONDS;
            if (t >= 1) {
                running_ = false;
            } else {
                t = t * t * (3 - 2 * t);
                std::vector<bool> used(from_.size(), false);
                std::vector<Placement> mixed;
                // the ones going, first, under the rest
                std::vector<Placement> to = view.placements;
                std::vector<int> pair(to.size(), -1);
                for (size_t i = 0; i < to.size(); i++) {
                    for (size_t k = 0; k < from_.size(); k++) {
                        if (!used[k] && from_[k].screen == to[i].screen && (from_[k].blur > 0) == (to[i].blur > 0)) {
                            used[k] = true, pair[i] = int(k);
                            break;
                        }
                    }
                }
                for (size_t k = 0; k < from_.size(); k++) {
                    if (used[k]) continue;
                    Placement going = from_[k];
                    going.opacity *= 1 - t;
                    mixed.push_back(going);
                }
                for (size_t i = 0; i < to.size(); i++) {
                    Placement p = to[i];
                    if (pair[i] >= 0) {
                        const Placement &a = from_[pair[i]];
                        for (int c = 0; c < 4; c++) p.to[c] = a.to[c] + (p.to[c] - a.to[c]) * t, p.from[c] = a.from[c] + (p.from[c] - a.from[c]) * t;
                        p.brightness = a.brightness + (p.brightness - a.brightness) * t;
                        p.opacity = a.opacity + (p.opacity - a.opacity) * t;
                        p.blur = a.blur + (p.blur - a.blur) * t;
                    } else {
                        float rise = (p.to[3] - p.to[1]) * 0.15f * (1 - t);
                        p.to[1] += rise, p.to[3] += rise;
                        p.opacity *= t;
                    }
                    mixed.push_back(p);
                }
                view.placements = mixed;
            }
        }
        shown_ = view.placements;
    }

private:
    std::string layout_;
    std::vector<VulkanPresenter::Placement> from_, shown_;
    std::chrono::steady_clock::time_point start_;
    bool running_ = false;
};

// how many of the host's pixels a 3DS pixel is drawn as, each way: as many
// as fill the resolution asked for (a size, or the window's) with the
// screens shown, both stacked (480 rows) or the top one alone (240); side
// by side, the top one with the small bottom one beside it
float resolution_scale(const Settings &s, bool both, int window_width, int window_height) {
    float width = 0, height = 0;
    if (s.video.resolution == "window") width = float(window_width), height = float(window_height);
    else if (std::sscanf(s.video.resolution.c_str(), "%fx%f", &width, &height) != 2) return 1;
    if (s.video.layout == "side")
        return std::clamp(std::min(width / (top_width(s) + 320 * frontend::SIDE_SMALL), height / 240.0f), 1.0f, 8.0f);
    return std::clamp(std::min(width / top_width(s), height / (both ? 480.0f : 240.0f)), 1.0f, 8.0f);
}

using frontend::Bindings;

int fail(const std::string &message) {
    std::fprintf(stderr, "%s\n", message.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "runtime", message.c_str(), nullptr);
    return 1;
}

// the command line: --config, --setup, or the game's six files as before
// the settings; the settings read from the config file
void read_settings(int argc, char **argv, Settings &settings, std::filesystem::path &config_file, bool &setup) {
    config_file = frontend::default_path();
    std::vector<std::string> positional;
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "--config") && i + 1 < argc) config_file = frontend::path_of(argv[++i]);
        else if (!std::strcmp(argv[i], "--setup")) setup = true;
        else positional.push_back(argv[i]);
    }
    std::string error;
    if (!frontend::load(config_file, settings, error)) {
        std::fprintf(stderr, "%s: %s (the defaults instead)\n", frontend::utf8(config_file).c_str(), error.c_str());
    }
    if (positional.size() >= 6) {
        settings.game = {positional[0], positional[1], positional[2], positional[3], positional[4], positional[5]};
    }
}

// the overlay (Dear ImGui) on the presenter's device
void start_overlay(SDL_Window *window, VulkanPresenter &presenter, const std::string &ui_font, frontend::PortUi *port_ui,
                   const std::string &ui_art, frontend::PortMenu *menu) {
    ImGui_ImplSDL3_InitForVulkan(window);
    // the port's UI's font, large, drawn smaller (ImGui's own stays the first)
    ImGui::GetIO().Fonts->AddFontDefault();
    // the port's look for the menu: its fonts and style
    if (menu) menu->start(SDL_GetWindowDisplayScale(window) > 0 ? SDL_GetWindowDisplayScale(window) : 1.0f);
    ImFont *font = nullptr;
    std::error_code missing;
    if (!ui_font.empty() && std::filesystem::exists(frontend::path_of(ui_font), missing))
        font = ImGui::GetIO().Fonts->AddFontFromFileTTF(ui_font.c_str(), 48.0f);
    // and the port's UI's pictures, in the same atlas
    if (port_ui) {
        const char *base = SDL_GetBasePath();
        port_ui->start(font, base ? frontend::path_of(base) : std::filesystem::path(), ui_art);
    }
    VkFormat format = presenter.format();
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = presenter.api_version();
    info.Instance = presenter.instance();
    info.PhysicalDevice = presenter.physical();
    info.Device = presenter.device();
    info.QueueFamily = presenter.family();
    info.Queue = presenter.queue();
    info.DescriptorPool = presenter.overlay_pool();
    info.MinImageCount = 2;
    info.ImageCount = 3;
    info.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    info.UseDynamicRendering = true;
    info.PipelineRenderingCreateInfo = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR};
    info.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineRenderingCreateInfo.pColorAttachmentFormats = &format;
    ImGui_ImplVulkan_Init(&info);
    // its font goes up through the queue the renderer shares
    std::lock_guard g(presenter.queue_lock());
    ImGui_ImplVulkan_CreateFontsTexture();
}

struct AudioPacing {
    bool prebuffering = false;
    float ratio = 1.0f;

    void change_speed(SDL_AudioStream *sound, unsigned speed) {
        if (!sound) return;
        prebuffering = speed == 2 && SDL_PauseAudioStreamDevice(sound);
        ratio = speed == 2 ? 2.0f : 1.0f;
        SDL_ClearAudioStream(sound);
        SDL_SetAudioStreamFrequencyRatio(sound, ratio);
        if (!prebuffering) SDL_ResumeAudioStreamDevice(sound);
    }
};

void feed_sound(SDL_AudioStream *sound, std::vector<int16_t> &out, std::atomic<uint64_t> &starved,
                unsigned speed, AudioPacing &pacing) {
    // local (tests): RUNTIME_SOUND_DUMP=<file> keeps what the game played, raw 16-bit stereo
    if (!out.empty()) {
        static const char *dump_name = SDL_getenv("RUNTIME_SOUND_DUMP");
        static std::FILE *dump_file = dump_name ? std::fopen(dump_name, "wb") : nullptr;
        if (dump_file) std::fwrite(out.data(), 2, out.size(), dump_file), std::fflush(dump_file);
    }
    if (out.empty()) return;
    if (!sound) {
        out.clear();
        return;
    }
    const int bytes_per_host_second = int(AUDIO_RATE) * 4 * int(speed);
    const int target = bytes_per_host_second * (speed == 2 ? 100 : 60) / 1000;
    const int queued = std::max(0, SDL_GetAudioStreamQueued(sound));
    const int bytes = int(out.size() * sizeof(out[0]));
    if (!pacing.prebuffering) {
        if (queued < bytes_per_host_second / 200) starved++;
        const float off = std::clamp(float(queued - target) / target, -1.0f, 1.0f);
        // At ×2, match slower guest audio production before the queue runs dry.
        // Smooth changes over several DSP blocks to avoid audible pitch jumps.
        const float adjustment = speed == 2 && off < 0 ? 0.25f : 0.005f;
        const float ratio = float(speed) * (1.0f + adjustment * off);
        pacing.ratio += (ratio - pacing.ratio) * (speed == 2 ? 0.025f : 1.0f);
        SDL_SetAudioStreamFrequencyRatio(sound, pacing.ratio);
    }
    if (queued < bytes_per_host_second / 4 && SDL_PutAudioStreamData(sound, out.data(), bytes)) {
        if (pacing.prebuffering && queued + bytes >= target)
            pacing.prebuffering = !SDL_ResumeAudioStreamDevice(sound);
    }
    out.clear();
}

// the right stick as a pointer on the bottom screen, for the single screen
// (no touch screen): the stick moves it (slowly near the middle, a screen's
// width a second at the edge), its click (R3) or R2 held touches there. Drawn
// while it moves or touches, gone three seconds after
struct Pointer {
    float x = 160, y = 120;
    bool touching = false, moved = false;
    float idle = 1e9f; // seconds since it last moved or touched

    void update(SDL_Gamepad *pad, float seconds) {
        moved = false;
        // R3 or R2 (the right trigger, half pressed)
        touching = pad && (SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_RIGHT_STICK) ||
                           SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 16000);
        if (pad) {
            float sx = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.0f;
            float sy = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0f;
            float m = std::hypot(sx, sy);
            if (m > 0.2f) {
                float k = std::min((m - 0.2f) / 0.8f, 1.0f), speed = 40 + 320 * k * k;
                x = std::clamp(x + sx / m * speed * seconds, 0.0f, 319.0f);
                y = std::clamp(y + sy / m * speed * seconds, 0.0f, 239.0f);
                moved = true;
            }
        }
        idle = moved || touching ? 0 : idle + seconds;
    }
    bool shown() const { return idle < 3; }
};

// the input, from the keyboard and the gamepad together, and the mouse on
// the bottom screen, wherever the view last shown places it, as the stylus
// (or on the port's UI, where what it stands for is), else the pointer's
// touch where the view shows it
Input read_input(const Bindings &bindings, const frontend::SpeedControls &speed_controls, SDL_Gamepad *gamepad,
                 SDL_Window *window, const VulkanPresenter::View &shown,
                 const Pointer &pointer, const frontend::PortUi *port_ui, const frontend::TouchControls &touch) {
    Input now;
    const bool *keys = SDL_GetKeyboardState(nullptr);
    float circle[4] = {}; // up, down, left, right
    for (size_t i = 0; i < std::size(frontend::BUTTONS); i++) {
        bool held = bindings.keys[i] != SDL_SCANCODE_UNKNOWN && keys[bindings.keys[i]];
        if (gamepad) held |= speed_controls.game_button(bindings.pad[i]);
        if (!held) continue;
        if (frontend::BUTTONS[i].bit) now.buttons |= frontend::BUTTONS[i].bit;
        else circle[i - 12] = 1;
    }
    float cx = circle[3] - circle[2], cy = circle[0] - circle[1];
    if (gamepad) {
        float gx = SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX) / 32767.0f;
        float gy = -SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY) / 32767.0f;
        if (std::abs(gx) > std::abs(cx)) cx = gx;
        if (std::abs(gy) > std::abs(cy)) cy = gy;
    }
    // the controls on a touch screen, over the rest
    now.buttons |= touch.buttons();
    if (touch.circle_x() || touch.circle_y()) cx = touch.circle_x(), cy = touch.circle_y();
    now.circle_x = cx;
    now.circle_y = cy;
    float mx = 0, my = 0, bx = 0, by = 0;
    SDL_MouseButtonFlags mouse = SDL_GetMouseState(&mx, &my);
    // on a touch screen the stylus is the finger on none of the controls (the
    // mouse SDL makes of the first finger could be on one)
    if (touch.menu_button) {
        mouse = 0;
        if (std::optional<ImVec2> at = touch.stylus()) mouse = SDL_BUTTON_LMASK, mx = at->x, my = at->y;
    }
    // the mouse in the window's points, the view in its pixels
    float density = SDL_GetWindowPixelDensity(window);
    if ((mouse & SDL_BUTTON_LMASK) && port_ui && port_ui->click(mx, my, bx, by)) { // the window's points, both
        now.touch = std::make_pair(uint16_t(std::clamp(bx, 0.0f, 319.0f)), uint16_t(std::clamp(by, 0.0f, 239.0f)));
    } else if ((mouse & SDL_BUTTON_LMASK) && VulkanPresenter::on_bottom(shown, mx * density, my * density, bx, by)) {
        now.touch = std::make_pair(uint16_t(std::clamp(bx, 0.0f, 319.0f)), uint16_t(std::clamp(by, 0.0f, 239.0f)));
    } else if (float wx, wy; pointer.touching && VulkanPresenter::from_bottom(shown, pointer.x, pointer.y, wx, wy)) {
        now.touch = std::make_pair(uint16_t(pointer.x), uint16_t(pointer.y));
    }
    return now;
}

// game.record (the launcher's "Record the input", or RUNTIME_RECORD=1): the
// input as the game takes it, a line each time it changes, in the format of
// Zakuro's recordings that boot plays back (RUNTIME_REPLAY): "clock <ms>",
// then "<vertical blank> <buttons, hex> <circle x> <circle y> <touch x>
// <touch y> 0 0 0 0" (-1 for no touch). Kept in recordings/<date>/ beside
// the settings, input.rec with user/, the saves as they were at the start
struct Recorder {
    std::ofstream out;
    bool started = false;
    uint32_t buttons = ~0u;
    float x = 2, y = 2;
    int tx = -2, ty = -2;

    // the saves copied, the file opened; false with why
    bool start(const std::filesystem::path &settings_file, const std::string &user, uint64_t clock, std::string &error) {
        namespace fs = std::filesystem;
        char stamp[32];
        std::time_t now = std::time(nullptr);
        std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&now));
        fs::path folder = settings_file.parent_path() / "recordings" / stamp;
        std::error_code ec;
        fs::create_directories(folder, ec);
        fs::copy(frontend::path_of(user), folder / "user", fs::copy_options::recursive, ec);
        if (ec) {
            error = "recording: the saves not copied: " + ec.message();
            return false;
        }
        out.open(folder / "input.rec");
        if (!out) {
            error = "recording: " + frontend::utf8(folder / "input.rec") + " not made";
            return false;
        }
        out << "clock " << clock << "\n";
        out.flush();
        std::fprintf(stderr, "recording into %s\n", frontend::utf8(folder).c_str());
        started = true;
        return true;
    }

    void take(uint64_t vblank, const Input &in) {
        if (!started) return;
        int nx = in.touch ? int(in.touch->first) : -1, ny = in.touch ? int(in.touch->second) : -1;
        if (in.buttons == buttons && in.circle_x == x && in.circle_y == y && nx == tx && ny == ty) return;
        buttons = in.buttons, x = in.circle_x, y = in.circle_y, tx = nx, ty = ny;
        char line[128];
        std::snprintf(line, sizeof line, "%llu %x %.4f %.4f %d %d 0.0 0.0 0.0 0.0\n", (unsigned long long)vblank, buttons, x, y, tx, ty);
        out << line;
        out.flush();
    }
};

// RUNTIME_DUMP=folder: the first RUNTIME_DUMP_COUNT (600) top screens shown,
// as <frame>-<part>-<game|between>.ppm, to look at what the player showed
struct Dump {
    const char *folder = SDL_getenv("RUNTIME_DUMP");
    int left = SDL_getenv("RUNTIME_DUMP_COUNT") ? std::atoi(SDL_getenv("RUNTIME_DUMP_COUNT")) : 600;
    int skip = SDL_getenv("RUNTIME_DUMP_SKIP") ? std::atoi(SDL_getenv("RUNTIME_DUMP_SKIP")) : 0; // shown frames left out first

    void take(const Frame &f) {
        if (!folder || left <= 0 || f.screens[0].rgba.empty()) return;
        if (skip > 0) { skip--; return; }
        left--;
        char name[512];
        std::snprintf(name, sizeof name, "%s/%06llu-%d-%s.ppm", folder, (unsigned long long)f.number, f.part, f.between ? "between" : "game");
        const Picture &p = f.screens[0];
        std::ofstream out(frontend::path_of(name), std::ios::binary);
        out << "P6\n" << p.width << " " << p.height << "\n255\n";
        std::string rgb(p.rgba.size() / 4 * 3, 0);
        for (size_t i = 0, o = 0; i < p.rgba.size(); i += 4, o += 3) rgb[o] = char(p.rgba[i]), rgb[o + 1] = char(p.rgba[i + 1]), rgb[o + 2] = char(p.rgba[i + 2]);
        out.write(rgb.data(), std::streamsize(rgb.size()));
    }
};

// how each second went: for the overlay's corner, RUNTIME_STATS's line, and
// the first draw of a session asking for what the renderer does not do yet,
// noted beside the config so any session tells
class Tally {
public:
    Tally(const std::filesystem::path &config_file) : lacks_(config_file.parent_path() / "renderer-lacks.txt") {}
    frontend::Stats stats; // the last second's
    std::atomic<uint64_t> starved{0}; // sound queued at under 5 ms when more came

    void shown(std::chrono::steady_clock::time_point at) {
        counting_.worst_ms = std::max(counting_.worst_ms, std::chrono::duration<double, std::milli>(at - last_shown_).count());
        last_shown_ = at;
        counting_.shown++;
    }

    void tick(std::chrono::steady_clock::time_point at, const Frame &showing, System &system, Services &services,
              VulkanRenderer &vulkan) {
        if (at - second_ < std::chrono::seconds(1)) return;
        counting_.gpu_ms = (showing.busy - busy_before_) * 1000;
        counting_.idle_ms = (system.idle - idle_before_) * 1000;
        stats = counting_;
        static constexpr const char *LACKING[2] = {"gas", "geometry shader modes"};
        for (int i = 0; i < 2; i++) {
            if (!vulkan.stats.lacking[i] || told_[i]) continue;
            told_[i] = true;
            std::time_t now = std::time(nullptr);
            char when[32];
            std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
            std::ofstream(lacks_, std::ios::app) << when << ": " << LACKING[i] << ", frame " << showing.number << "\n";
            if (print_) std::printf("the renderer lacks %s (frame %llu)\n", LACKING[i], (unsigned long long)showing.number);
        }
        if (print_) {
            std::printf("shown %d, the game's pictures %llu, worst gap %.0f ms, gpu %.0f ms, idle %.0f ms, the host's GPU %.0f ms; "
                        "sound: %llu DSP frames, %llu let go, starved %llu times\n",
                        stats.shown, (unsigned long long)(services.pictures - pictures_before_), stats.worst_ms, stats.gpu_ms,
                        stats.idle_ms, (vulkan.stats.gpu_seconds - host_gpu_before_) * 1000,
                        (unsigned long long)(services.dsp_frames - dsp_before_),
                        (unsigned long long)(services.dsp_dropped - dropped_before_), (unsigned long long)starved.exchange(0));
            std::fflush(stdout);
        }
        dsp_before_ = services.dsp_frames;
        dropped_before_ = services.dsp_dropped;
        host_gpu_before_ = vulkan.stats.gpu_seconds;
        pictures_before_ = services.pictures;
        counting_ = {};
        second_ = at;
        busy_before_ = showing.busy;
        idle_before_ = system.idle;
    }

private:
    std::filesystem::path lacks_;
    const bool print_ = SDL_getenv("RUNTIME_STATS") != nullptr;
    frontend::Stats counting_;
    std::chrono::steady_clock::time_point second_ = std::chrono::steady_clock::now(), last_shown_ = second_;
    bool told_[2]{};
    double busy_before_ = 0, idle_before_ = 0, host_gpu_before_ = 0;
    uint64_t pictures_before_ = 0, dsp_before_ = 0, dropped_before_ = 0;
};

// local (tests): RUNTIME_SLOW=1 tells of each of the game's pictures that came later than
// usual (more vertical blanks than most of the sixteen before it): where the game's thread
// spent the time, and what the GPU's thread did meanwhile. On the game's thread.
void slow_take(System &system, Services &services, AsyncGpu *async, VulkanRenderer &vulkan) {
    using clock = std::chrono::steady_clock;
    struct Before {
        double code = 0, interpreter = 0, syscalls = 0, schedule = 0, outside = 0, idle = 0, waited = 0;
        double vertices = 0, render = 0, sync = 0, host = 0;
        uint64_t interpreted = 0, uploads = 0, write_backs = 0, draws = 0, translated = 0;
        double by_svc[256]{};
    };
    static Before b;
    static std::map<std::string, double> services_before;
    static uint64_t pictures = 0, blank = 0, count = 0;
    static int spans[16]{};
    static const clock::time_point start = clock::now();
    static clock::time_point at = start;
    if (services.pictures == pictures) return;
    pictures = services.pictures;
    auto now = clock::now();
    int span = int(services.vblanks - blank);
    blank = services.vblanks;
    int usual = 0, most = 0;
    for (int a : spans) {
        int n = 0;
        for (int c : spans) n += c == a;
        if (a > 0 && n > most) most = n, usual = a;
    }
    const auto &pr = system.profile;
    const auto &st = vulkan.stats;
    if (count >= 16 && usual > 0 && span > usual) {
        int top = 0;
        double top_s = 0;
        for (int i = 0; i < 256; i++)
            if (double d = pr.by_svc[i] - b.by_svc[i]; d > top_s) top_s = d, top = i;
        std::string service = "none";
        double service_s = 0;
        for (const auto &[name, seconds] : pr.by_service)
            if (double d = seconds - services_before[name]; d > service_s) service_s = d, service = name;
        std::printf("slow picture at %.1f s: %d blanks (usually %d), %.0f ms: service %s %.1f, code %.1f, interpreter %.1f (%llu instructions), "
                    "syscalls %.1f (most 0x%02X %.1f), schedule %.1f, outside %.1f, idle %.1f, waited for the GPU %.1f; "
                    "GPU thread: vertices %.1f, render %.1f, sync %.1f, host GPU %.1f, %llu draws (%llu not translated), "
                    "%llu uploads, %llu write-backs\n",
                    std::chrono::duration<double>(now - start).count(), span, usual,
                    std::chrono::duration<double, std::milli>(now - at).count(), service.c_str(), service_s * 1000,
                    (pr.code - b.code) * 1000,
                    (pr.interpreter - b.interpreter) * 1000, (unsigned long long)(system.interpreted - b.interpreted),
                    (pr.syscalls - b.syscalls) * 1000, top, top_s * 1000, (pr.schedule - b.schedule) * 1000,
                    (pr.outside - b.outside) * 1000, (system.idle - b.idle) * 1000, ((async ? async->waited : 0) - b.waited) * 1000,
                    (st.time_vertices - b.vertices) * 1000, (st.time_render - b.render) * 1000, (st.time_sync - b.sync) * 1000,
                    (st.gpu_seconds - b.host) * 1000, (unsigned long long)(st.draws - b.draws),
                    (unsigned long long)((st.draws - b.draws) - (st.translated_draws - b.translated)),
                    (unsigned long long)(st.uploads - b.uploads), (unsigned long long)(st.write_backs - b.write_backs));
    }
    spans[count++ % 16] = span;
    services_before = pr.by_service;
    at = now;
    b.code = pr.code, b.interpreter = pr.interpreter, b.syscalls = pr.syscalls, b.schedule = pr.schedule, b.outside = pr.outside;
    b.idle = system.idle, b.waited = async ? async->waited : 0;
    b.vertices = st.time_vertices, b.render = st.time_render, b.sync = st.time_sync, b.host = st.gpu_seconds;
    b.interpreted = system.interpreted, b.uploads = st.uploads, b.write_backs = st.write_backs, b.draws = st.draws;
    b.translated = st.translated_draws;
    for (int i = 0; i < 256; i++) b.by_svc[i] = pr.by_svc[i];
}

} // namespace

#ifdef __ANDROID__
// Android: frontend/android_main.cpp runs the launcher, then this, in one
// program (libmain.so)
int player_main(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
    Settings settings;
    std::filesystem::path config_file;
    bool setup = false;
    read_settings(argc, argv, settings, config_file, setup);
    std::string error;

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO)) return fail(std::string("SDL: ") + SDL_GetError());
    constexpr int SCALE = 2;
    // its windows to the front as they open: started by the launcher, which
    // closes then, Windows would otherwise keep them behind what came forward
    SDL_SetHint(SDL_HINT_FORCE_RAISEWINDOW, "1");
    auto to_front = [](SDL_Window *w) {
        if (!w) return;
        if (SDL_GetWindowFlags(w) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(w);
        SDL_RaiseWindow(w);
    };
    SDL_Window *window = SDL_CreateWindow("runtime", 400 * SCALE, 480 * SCALE, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);
    to_front(window);
    SDL_Renderer *renderer = SDL_CreateRenderer(window, nullptr);
    if (!window || !renderer) return fail(std::string("SDL: ") + SDL_GetError());
    frontend::ui_init(window, renderer);

    const bool asked = setup || !settings.game_ready();
    if (asked && !frontend::launcher(window, renderer, settings, config_file)) {
        frontend::ui_shutdown();
        SDL_Quit();
        return 0;
    }

    // the game, opened as boot opens it (session.h)
    Session session;
    const auto &g = settings.game;
    // the modules (CROs) the game has loaded, by name, for the single
    // screen's scenes; told on the game's thread
    std::mutex modules_lock;
    std::set<std::string> modules;
    auto on_module = [&](const std::string &name, uint32_t base) {
        std::lock_guard g(modules_lock);
        if (base) modules.insert(name);
        else modules.erase(name);
    };
    // recording: the saves copied before the game reads them
    Recorder recorder;
    const Config config{};
    if ((g.record || SDL_getenv("RUNTIME_RECORD")) && !recorder.start(config_file, g.user, config.boot_clock_ms, error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
    }
    if (!session.open({g.exheader, g.code, g.library, g.game, g.update, g.user, g.decomp, g.mods, g.shiny_denominator},
                      config, error, on_module)) return fail(error);
    // the scenes, from the port's file
    frontend::Scenes scenes;
    {
        std::filesystem::path file = g.layouts.empty() ? std::filesystem::path() : frontend::path_of(g.layouts);
        if (file.empty()) {
            if (const char *base = SDL_GetBasePath()) file = frontend::path_of(base) / "single-screen.toml";
        }
        if (!file.empty() && !scenes.read(file, error)) std::fprintf(stderr, "%s\n", error.c_str());
    }
    // the window named after the game, as its icon names it
    if (!session.title.empty()) SDL_SetWindowTitle(window, session.title.c_str());
    System &system = *session.system;
    Services &handlers = *session.services;
    // the renderer, on a device that presents to the window as well: the
    // launcher's SDL renderer and its overlay go
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    SDL_DestroyRenderer(renderer);
    renderer = nullptr;
    // after the setup screen drew in it, a window of its own for Vulkan:
    // what the SDL renderer (Direct3D) showed in a window stays over
    // Vulkan's pictures there
    if (asked) {
        int x = 0, y = 0, w = 0, h = 0;
        SDL_GetWindowPosition(window, &x, &y);
        SDL_GetWindowSize(window, &w, &h);
        SDL_DestroyWindow(window);
        window = SDL_CreateWindow(session.title.empty() ? "runtime" : session.title.c_str(), w, h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);
        if (!window) return fail(std::string("SDL: ") + SDL_GetError());
        SDL_SetWindowPosition(window, x, y);
        to_front(window);
    }
    SDL_Surface *app_icon = nullptr;
#ifdef __APPLE__
    // SDL also sets the process's Dock icon on macOS.
    if (const char *icon_path = SDL_getenv("RUNTIME_APP_ICON")) app_icon = SDL_LoadPNG(icon_path);
#endif
    if (app_icon) {
        SDL_SetWindowIcon(window, app_icon);
        SDL_DestroySurface(app_icon);
    } else if (runtime::Icon icon; !g.game.empty() && runtime::read_icon(frontend::path_of(g.game), icon)) {
        SDL_Surface *large = SDL_CreateSurfaceFrom(48, 48, SDL_PIXELFORMAT_RGBA32, icon.large.data(), 48 * 4);
        SDL_Surface *small = SDL_CreateSurfaceFrom(24, 24, SDL_PIXELFORMAT_RGBA32, icon.small.data(), 24 * 4);
        if (large && small) SDL_AddSurfaceAlternateImage(large, small);
        if (large) SDL_SetWindowIcon(window, large);
        SDL_DestroySurface(small);
        SDL_DestroySurface(large);
    }
    Uint32 extension_count = 0;
    const char *const *extension_names = SDL_Vulkan_GetInstanceExtensions(&extension_count);
    std::vector<std::string> extensions(extension_names, extension_names + extension_count);
    pica::Pica pica_gpu(system.memory);
    VulkanRenderer vulkan(system.memory, extensions);
    if (!vulkan.ready()) {
        return fail("the game needs Vulkan, which this computer's GPU or driver does not give (" + vulkan.error + ")");
    }
    pica_gpu.backend = &vulkan;
    // the frames read back to the CPU only for RUNTIME_DUMP; the window
    // shows them straight from the GPU
    vulkan.cpu_pictures = SDL_getenv("RUNTIME_DUMP") != nullptr;
    VulkanPresenter presenter(vulkan, [&](VkInstance instance, VkSurfaceKHR *surface) {
        return SDL_Vulkan_CreateSurface(window, instance, nullptr, surface);
    });
    if (!presenter.ready()) return fail("the window cannot show Vulkan's pictures (" + presenter.error + ")");
    // the port's own UI (port_ui.h), when its code has one, and its font:
    // the settings', else beside the player
    std::unique_ptr<frontend::PortUi> port_ui = session.decomp ? frontend::make_port_ui(*session.decomp) : nullptr;
    std::string font_file = settings.game.ui_font;
    if (const char *base = SDL_GetBasePath(); base && font_file.empty()) font_file = frontend::utf8(frontend::path_of(base) / "ui.ttf");
    // and the port's look for the menu, for this game
    std::unique_ptr<frontend::PortMenu> port_menu = frontend::make_port_menu(session.exheader.program_id);
    start_overlay(window, presenter, font_file, port_ui.get(), settings.game.ui_art, port_menu.get());
    // the game's vertex programs as shaders, made once and kept beside the settings
    vulkan.cache_in(frontend::utf8(config_file.parent_path() / "shaders"));
    // texture packs: Azahar's layout beside the settings (load/textures/<title
    // id>), the packs installed for Azahar itself, and the runtime's own
    // textures/ from before; and the dump, in Azahar's layout too
    const std::string title_id = runtime::title_folder(session.exheader.program_id);
    if (settings.video.hd_textures) {
        std::vector<std::filesystem::path> folders{config_file.parent_path() / "load" / "textures" / title_id};
        if (settings.video.azahar_textures) {
            for (const std::filesystem::path &azahar : azahar_folders()) folders.push_back(azahar / "load" / "textures" / title_id);
        }
        folders.push_back(config_file.parent_path() / "textures");
        vulkan.textures_from(folders, [](const std::filesystem::path &file, std::vector<uint8_t> &rgba,
                                         uint32_t &w, uint32_t &h) {
            SDL_Surface *loaded = SDL_LoadPNG(frontend::utf8(file).c_str());
            if (!loaded) return false;
            SDL_Surface *s = SDL_ConvertSurface(loaded, SDL_PIXELFORMAT_ABGR8888); // bytes R, G, B, A
            SDL_DestroySurface(loaded);
            if (!s) return false;
            w = uint32_t(s->w), h = uint32_t(s->h);
            rgba.resize(size_t(w) * h * 4);
            for (uint32_t y = 0; y < h; y++)
                std::memcpy(&rgba[size_t(y) * w * 4], static_cast<const uint8_t *>(s->pixels) + size_t(y) * s->pitch, size_t(w) * 4);
            SDL_DestroySurface(s);
            return true;
        }, settings.video.preload_textures);
    }
    if (settings.video.dump_textures) {
        vulkan.dump_textures(config_file.parent_path() / "dump" / "textures" / title_id, [](const std::filesystem::path &file,
                                                                                            const uint8_t *rgba, uint32_t w, uint32_t h) {
            SDL_Surface *s = SDL_CreateSurfaceFrom(int(w), int(h), SDL_PIXELFORMAT_ABGR8888, const_cast<uint8_t *>(rgba), int(w * 4));
            bool saved = s && SDL_SavePNG(s, frontend::utf8(file).c_str());
            SDL_DestroySurface(s);
            return saved;
        });
    }
    // the GPU on a thread of its own, beside the game's (async_gpu.h);
    // RUNTIME_SYNC_GPU=1 keeps it on the game's, to compare
    std::unique_ptr<AsyncGpu> async; // declared after what it drives: it goes first
    if (!SDL_getenv("RUNTIME_SYNC_GPU")) async = std::make_unique<AsyncGpu>(pica_gpu, system.memory);
    handlers.gpu = async ? static_cast<Gpu *>(async.get()) : &pica_gpu;

    SDL_Gamepad *gamepad = nullptr;
    // the DSP's frames as they come, at its own rate; SDL resamples
    SDL_AudioSpec spec{SDL_AUDIO_S16, 2, int(AUDIO_RATE)};
    SDL_AudioStream *sound = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (sound) SDL_ResumeAudioStreamDevice(sound);

    // what the settings say, applied now and whenever the overlay moves them
    Bindings bindings;
    frontend::SpeedControls speed_controls;
    bool both = true;
    auto apply = [&] {
        bindings.resolve(settings);
        speed_controls.resolve(settings);
        for (auto &key : bindings.keys)
            if (speed_controls.keyboard(key)) key = SDL_SCANCODE_UNKNOWN;
        SDL_SetWindowFullscreen(window, settings.video.fullscreen || ON_PHONE);
        both = settings.video.layout == "both";
        if (sound) SDL_SetAudioStreamGain(sound, settings.audio.mute ? 0.0f : settings.audio.volume / 100.0f);
        vulkan.between_still = settings.video.between_still;
    };
    apply();
    frontend::Overlay overlay;
    overlay.menu = port_menu.get();
    Tally tally(config_file);

    // The window thread owns SDL. The game samples its latest state once
    // per guest refresh, without waiting for a host presentation.
    std::mutex input_lock;
    frontend::InputLatch input;
    std::atomic<bool> quit{false};
    // RUNTIME_PLAY_SPEED is a starting speed for the replay and performance checks.
    unsigned speed = 1;
    if (const char *env = SDL_getenv("RUNTIME_PLAY_SPEED"))
        for (auto rate : frontend::SpeedControls::multipliers)
            if (std::string_view(env) == std::to_string(rate)) speed = rate;
    std::atomic<unsigned> requested_speed{speed};
    // Test replays can also schedule speed changes as "vblank multiplier" rows.
    const char *replay_speed_file = SDL_getenv("RUNTIME_PLAY_SPEED_INPUT");
    std::atomic<unsigned> replay_speed_request{0};
    vulkan.fast_forward = speed != 1;
    auto speed_changed_at = std::chrono::steady_clock::time_point{};
    const uint64_t original_vblank_ticks = handlers.vblank_ticks.load(std::memory_order_relaxed);
    auto set_speed = [&](unsigned rate) {
        speed = speed == rate ? 1 : rate;
        speed_changed_at = std::chrono::steady_clock::now();
        handlers.vblank_ticks.store(original_vblank_ticks, std::memory_order_relaxed);
        vulkan.between = speed == 1 ? between_parts(settings, window) : 0;
        vulkan.fast_forward = speed != 1;
        requested_speed.store(speed, std::memory_order_relaxed);
    };
    // the top screen's shape for the port's widescreen (a game's code that
    // has port_top_aspect frames its 3D wider, Solstice's native/widescreen.c):
    // the shape the player shows it at, 0 for the 3DS's own, written into the
    // game's memory on its thread
    std::atomic<float> top_aspect{0};
    // and the port's options (its code's PORT_OPTIONs, as Solstice's no
    // bloom ghosting), each word as the settings have it
    struct OptionWord {
        uint32_t at;
        std::atomic<uint32_t> value;
    };
    std::deque<OptionWord> option_words;
    // the cheats on, as the menu has them (input_lock), run each blank
    std::vector<bool> cheats_on;
    for (const Cheat &cheat : session.cheats) {
        overlay.cheats.emplace_back(cheat.name, cheat.enabled);
        cheats_on.push_back(frontend::cheat_on(settings, cheat.name, cheat.enabled));
    }
    uint64_t cheat_blank = ~0ull;
    // and what the port's code leaves for its UI, read each blank
    uint64_t ui_blank = ~0ull;
    uint32_t top_aspect_at = 0;
    if (session.decomp) {
        if (auto it = session.decomp->symbols.find("port_top_aspect"); it != session.decomp->symbols.end()) top_aspect_at = it->second;
        for (const runtime::DecompOption &option : session.decomp->options) {
            auto it = session.decomp->symbols.find(option.symbol);
            if (it == session.decomp->symbols.end()) continue;
            option_words.emplace_back(it->second, uint32_t(frontend::option_value(settings, option)));
        }
        overlay.options = &session.decomp->options;
    }
    system.fast_sleep_ns = [](uint64_t nanos) { SDL_DelayNS(nanos); };
    // Pokémon X's music streams and sound effects advance with the DSP's
    // sample clock. Clock it separately from the accelerated game.
    handlers.realtime_audio = session.exheader.program_id == 0x0004000000055D00ull;
    std::thread game([&] {
        unsigned game_speed = 1;
        unsigned audio_multiplier = 1;
        AudioPacing audio_pacing;
        auto stats_at = std::chrono::steady_clock::now();
        uint64_t stats_blanks = 0;
        const bool tell_speed = SDL_getenv("RUNTIME_SPEED_STATS") != nullptr;
        std::ifstream replay_speed;
        if (replay_speed_file) replay_speed.open(replay_speed_file);
        uint64_t next_speed_blank = 0;
        unsigned next_replay_speed = 0;
        bool speed_pending = bool(replay_speed >> next_speed_blank >> next_replay_speed);
        bool replaying = false;
        handlers.sample_input = [&] {
            if (!replaying) {
                std::lock_guard g(input_lock);
                handlers.input = input.take();
            }
            recorder.take(handlers.vblanks, handlers.input);
        };
        system.run([&] {
            if (unsigned rate = requested_speed.load(std::memory_order_relaxed); rate != game_speed) {
                system.set_clock_speed(rate);
                const unsigned next_audio_multiplier = rate <= 2 ? rate : 0;
                const unsigned playback = handlers.realtime_audio && rate <= 4 ? 1 : next_audio_multiplier;
                if (playback != audio_multiplier) {
                    handlers.audio.output.clear();
                    audio_pacing.change_speed(sound, playback);
                    audio_multiplier = playback;
                }
                game_speed = rate;
                if (tell_speed) {
                    std::printf("speed change x%u, blank %llu, DSP frame %llu\n", game_speed,
                                (unsigned long long)handlers.vblanks, (unsigned long long)handlers.dsp_frames);
                    std::fflush(stdout);
                }
            }
            // local (tests): RUNTIME_PLAY_INPUT=<recording> plays a recording's input
            // (the format above, as boot's RUNTIME_REPLAY) in the player itself, and
            // RUNTIME_PLAY_FRAMES=n ends the player at that vertical blank
            {
                struct Step { uint64_t frame; uint32_t buttons; float x, y; int tx, ty; };
                static std::vector<Step> steps;
                static size_t next = 0;
                static Step current{0, 0, 0, 0, -1, -1};
                static bool loaded = false;
                static uint64_t stop_at = 0;
                if (!loaded) {
                    loaded = true;
                    if (const char *frames = SDL_getenv("RUNTIME_PLAY_FRAMES")) stop_at = std::strtoull(frames, nullptr, 10);
                    if (const char *file = SDL_getenv("RUNTIME_PLAY_INPUT")) {
                        std::ifstream in(file);
                        std::string line;
                        std::getline(in, line);
                        while (std::getline(in, line)) {
                            Step st{};
                            unsigned buttons = 0;
                            if (std::sscanf(line.c_str(), "%llu %x %f %f %d %d", (unsigned long long *)&st.frame, &buttons, &st.x, &st.y, &st.tx, &st.ty) == 6) {
                                st.buttons = buttons;
                                steps.push_back(st);
                            }
                        }
                    }
                }
                replaying = !steps.empty();
                if (replaying) {
                    const size_t next_before = next;
                    while (next < steps.size() && steps[next].frame <= handlers.vblanks) current = steps[next++];
                    if (next != next_before && SDL_getenv("RUNTIME_LATPROBE"))
                        std::printf("lat replay vb=%llu buttons=%x x=%.1f y=%.1f\n", (unsigned long long)handlers.vblanks, current.buttons, current.x, current.y);
                    handlers.input.buttons = current.buttons;
                    handlers.input.circle_x = current.x;
                    handlers.input.circle_y = current.y;
                    handlers.input.touch.reset();
                    if (current.tx >= 0) handlers.input.touch = std::make_pair(uint16_t(current.tx), uint16_t(current.ty));
                }
                if (stop_at && handlers.vblanks >= stop_at) quit = true;
            }
            if (!cheats_on.empty() && handlers.vblanks != cheat_blank) {
                cheat_blank = handlers.vblanks;
                std::vector<bool> on;
                {
                    std::lock_guard g(input_lock);
                    on = cheats_on;
                }
                session.run_cheats(on, handlers.input.buttons);
            }
            if (top_aspect_at) system.memory.write32(top_aspect_at, std::bit_cast<uint32_t>(top_aspect.load()));
            for (const OptionWord &word : option_words) system.memory.write32(word.at, word.value.load());
            if (port_ui && handlers.vblanks != ui_blank) {
                ui_blank = handlers.vblanks;
                port_ui->blank(system.memory, handlers.vblanks);
            }
            handlers.tick(system);
            while (speed_pending && handlers.vblanks >= next_speed_blank) {
                if (next_replay_speed == 1 || next_replay_speed == 2 || next_replay_speed == 4 || next_replay_speed == 8)
                    replay_speed_request.store(next_replay_speed, std::memory_order_relaxed);
                speed_pending = bool(replay_speed >> next_speed_blank >> next_replay_speed);
            }
            if (static const bool slow = SDL_getenv("RUNTIME_SLOW") != nullptr; slow) slow_take(system, handlers, async.get(), vulkan);
            if (audio_multiplier) feed_sound(sound, handlers.audio.output, tally.starved, audio_multiplier, audio_pacing);
            else handlers.audio.output.clear();
            if (tell_speed) {
                const auto at = std::chrono::steady_clock::now();
                if (double seconds = std::chrono::duration<double>(at - stats_at).count(); seconds >= 1.0) {
                    std::printf("speed x%u, guest refreshes %.1f/s, blank %llu\n", game_speed,
                                double(handlers.vblanks - stats_blanks) / seconds,
                                (unsigned long long)handlers.vblanks);
                    stats_at = at;
                    stats_blanks = handlers.vblanks;
                }
            }
            return quit.load(std::memory_order_relaxed);
        });
        handlers.sample_input = {};
        quit = true;
    });

    Dump dump;
    const frontend::Scene *scene_shown = nullptr;
    Transition transition;
    // the view last shown, for the mouse; the single screen's panel
    VulkanPresenter::View shown_view;
    // the panel out or in (video.panel_shown, kept); RUNTIME_PANEL=1 out
    bool &panel_wanted = settings.video.panel_shown;
    if (SDL_getenv("RUNTIME_PANEL")) panel_wanted = true;
    float panel = 0;
    auto panel_at = std::chrono::steady_clock::now();
    float scale_wanted = 1;
    auto scale_since = std::chrono::steady_clock::now();
    std::deque<Frame> waiting;
    Frame showing;
    auto shown_at = std::chrono::steady_clock::now();
    Pointer pointer;
    auto pointer_at = std::chrono::steady_clock::now();
    // the 3DS's controls on the screen, on Android (a touch screen), hidden
    // while a gamepad is connected; the menu's button there always
    frontend::TouchControls touch;
#ifdef __ANDROID__
    touch.menu_button = true;
    touch.shown = !SDL_HasGamepad();
#endif
    // the port's UI up (as the layout last picked it), and its input's clock
    bool ui_up = false;
    auto ui_at = std::chrono::steady_clock::now();
    // L2 (the left trigger) swaps the screens, the bottom one where the top
    // one was and the other way round; pressed again, back
    bool swapped = false, l2_held = false;
    auto next_fast_present = std::chrono::steady_clock::time_point{};
    // local (tests): RUNTIME_LATPROBE=1, when the input changes and the pictures after it
    const bool latprobe = SDL_getenv("RUNTIME_LATPROBE") != nullptr;
    double latprobe_until = 0;
    auto latprobe_wall = [] { return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count(); };
    bool scan_gamepads = true;
    int window_w = 0, window_h = 0; // in its points, for the touch controls
    auto focused = [&] { return ON_PHONE || (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS); };
    auto poll_input = [&] {
        SDL_Event event;
        Input edges;
        bool reset = false;
        SDL_GetWindowSize(window, &window_w, &window_h);
        if (replay_speed_file) {
            const unsigned rate = replay_speed_request.exchange(0, std::memory_order_relaxed);
            if (rate && rate != speed) {
                set_speed(rate);
                waiting.clear();
            }
        }
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) quit = true;
            if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST) reset = true, edges = {};
            if (event.type == SDL_EVENT_GAMEPAD_ADDED && !gamepad) gamepad = SDL_OpenGamepad(event.gdevice.which);
            if (event.type == SDL_EVENT_GAMEPAD_REMOVED && gamepad && SDL_GetGamepadID(gamepad) == event.gdevice.which) {
                SDL_CloseGamepad(gamepad);
                gamepad = nullptr;
                scan_gamepads = reset = true;
                edges = {};
                speed_controls.gamepad(nullptr, false);
            }
            // a gamepad hides the controls on the screen, until none is left
            if (touch.menu_button && (event.type == SDL_EVENT_GAMEPAD_ADDED || event.type == SDL_EVENT_GAMEPAD_REMOVED))
                touch.shown = event.type == SDL_EVENT_GAMEPAD_REMOVED && !SDL_HasGamepad();
            // a finger on a control is the control's, not the game's touch
            if (touch.event(event, float(window_w), float(window_h)) && !overlay.open) continue;
#ifdef __ANDROID__
            // Android gives the window a new surface when the program comes
            // back from the background; its back button opens the menu
            if (event.type == SDL_EVENT_DID_ENTER_FOREGROUND) presenter.surface_changed();
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_AC_BACK && !event.key.repeat)
                overlay.open = !overlay.open;
#endif
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_F11 && !event.key.repeat) {
                settings.video.fullscreen = !settings.video.fullscreen;
                SDL_SetWindowFullscreen(window, settings.video.fullscreen || ON_PHONE);
            }
            if ((event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_TAB && !event.key.repeat) ||
                (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_LEFT_STICK)) {
                panel_wanted = !panel_wanted;
            }
            if (!overlay.open && focused() && event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.windowID == SDL_GetWindowID(window)) {
                if (unsigned rate = speed_controls.keyboard(event.key.scancode)) {
                    set_speed(rate);
                    waiting.clear();
                    continue;
                }
                bindings.press(edges, event.key.scancode, SDL_GAMEPAD_BUTTON_INVALID);
            }
            if ((event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_UP) &&
                gamepad && event.gbutton.which == SDL_GetGamepadID(gamepad)) {
                if (unsigned rate = speed_controls.event(event.gbutton, !overlay.open && focused())) {
                    set_speed(rate);
                    waiting.clear();
                }
                const auto button = SDL_GamepadButton(event.gbutton.button);
                if (speed_controls.game_button(button))
                    bindings.press(edges, SDL_SCANCODE_UNKNOWN, button);
            }
            overlay.event(event);
            if (overlay.open) reset = true, edges = {};
        }
        if (touch.menu()) overlay.open = !overlay.open;
        // a gamepad there already, or plugged in while the setup screen took
        // the events: the first one
        if (!gamepad && scan_gamepads) {
            scan_gamepads = false;
            int count = 0;
            if (SDL_JoystickID *pads = SDL_GetGamepads(&count)) {
                if (count > 0) gamepad = SDL_OpenGamepad(pads[0]);
                SDL_free(pads);
            }
        }
        const bool active = !overlay.open && focused();
        if (unsigned rate = speed_controls.gamepad(gamepad, active)) {
            set_speed(rate);
            waiting.clear();
        }
        {
            auto at = std::chrono::steady_clock::now();
            pointer.update(active ? gamepad : nullptr, std::chrono::duration<float>(at - pointer_at).count());
            pointer_at = at;
            // pointing wants the bottom screen: the panel comes out
            if (pointer.moved && settings.video.layout == "single") panel_wanted = true;
            // half pressed swaps, let go below a quarter before the next
            const int l2 = gamepad && active ? SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) : 0;
            if (!l2_held && l2 > 16000) swapped = !swapped, l2_held = true;
            else if (l2 < 8000) l2_held = false;
        }
        // none while the overlay is open; the port's UI takes what it moves on
        if (port_ui) port_ui->frame();
        Input now = active ? read_input(bindings, speed_controls, gamepad, window, shown_view, pointer, port_ui.get(), touch) : Input{};
        if (port_ui) {
            auto at = std::chrono::steady_clock::now();
            float seconds = std::chrono::duration<float>(at - ui_at).count(), bx, by;
            ui_at = at;
            if (port_ui->input(ui_up && !overlay.open, now.buttons, now.circle_y, seconds, bx, by))
                now.touch = std::make_pair(uint16_t(std::clamp(bx, 0.0f, 319.0f)), uint16_t(std::clamp(by, 0.0f, 239.0f)));
        }
        {
            std::lock_guard g(input_lock);
            if (reset || !active) input = {};
            if (active) input.publish(now, edges);
        }
        if (latprobe) {
            static uint32_t last_buttons = 0;
            static int last_x = 0, last_y = 0;
            const int cx = now.circle_x > 0.5f ? 1 : now.circle_x < -0.5f ? -1 : 0;
            const int cy = now.circle_y > 0.5f ? 1 : now.circle_y < -0.5f ? -1 : 0;
            if (now.buttons != last_buttons || cx != last_x || cy != last_y) {
                const double w = latprobe_wall();
                std::printf("lat in w=%.4f vb=%llu buttons=%x x=%d y=%d\n", w, (unsigned long long)handlers.vblanks, now.buttons, cx, cy);
                latprobe_until = w + 1.5;
                last_buttons = now.buttons, last_x = cx, last_y = cy;
            }
        }
    };
    VulkanPresenter::Pump pump;
    if (!ON_PHONE) pump = poll_input;
    bool submitted = false;
    double display_age = 0;
    while (!quit) {
        const bool waited = submitted && settings.video.vsync;
        submitted = false;
        if (waited) {
            presenter.wait_shown(pump);
            if (presenter.paced() && showing.arrived > 0) {
                const auto now = std::chrono::steady_clock::now().time_since_epoch();
                display_age = (std::chrono::duration<double>(now).count() - showing.arrived) * 1000;
            }
        }
        if (speed != 1) {
            const auto *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
            if (!settings.video.vsync || !presenter.paced() || (mode && mode->refresh_rate > 75.0f)) {
                constexpr auto interval = std::chrono::nanoseconds(1000000000 / 60);
                const auto now = std::chrono::steady_clock::now();
                if (next_fast_present < now - interval) next_fast_present = now;
                while (next_fast_present > std::chrono::steady_clock::now() && speed != 1 && !quit) {
                    const auto left = next_fast_present - std::chrono::steady_clock::now();
                    if (left <= std::chrono::milliseconds(2)) {
                        if (left.count() > 0) SDL_DelayPrecise(std::chrono::duration_cast<std::chrono::nanoseconds>(left).count());
                        break;
                    }
                    SDL_Delay(2);
                    poll_input();
                }
                next_fast_present += interval;
            }
        } else {
            next_fast_present = {};
        }
        // Allow one extra present only when missed refreshes coincide with
        // GPU load. A one-off CPU stall shouldn't add latency for seconds.
        if (waited && presenter.paced()) {
            static const char *fixed_depth = SDL_getenv("RUNTIME_PACE_DEPTH");
            static auto last_shown = std::chrono::steady_clock::now(), second_at = last_shown;
            static int late = 0, calm = 0;
            static double gpu_before = vulkan.stats.gpu_seconds;
            static const bool tell_depth = SDL_getenv("RUNTIME_LATPROBE") != nullptr;
            const auto at = std::chrono::steady_clock::now();
            if (std::chrono::duration<double>(at - last_shown).count() > 1.5 / 59.83) late++;
            last_shown = at;
            const double span = std::chrono::duration<double>(at - second_at).count();
            if (fixed_depth) {
                presenter.set_depth(std::atoi(fixed_depth) > 0 ? 1 : 0);
            } else if (span >= 1.0) {
                const double gpu_now = vulkan.stats.gpu_seconds, busy = (gpu_now - gpu_before) / span;
                gpu_before = gpu_now;
                calm = busy < 0.45 ? calm + 1 : 0;
                int depth = presenter.depth();
                if (depth == 0 && late >= 3 && busy >= 0.45) depth = 1, calm = 0;
                else if (depth == 1 && calm >= 3) depth = 0;
                if (depth != presenter.depth()) {
                    if (tell_depth) std::printf("pace depth %d (late %d, gpu %.0f %%)\n", depth, late, busy * 100);
                    presenter.set_depth(depth);
                }
                late = 0, second_at = at;
            }
        }
        poll_input();

        // Keep only the newest blank, including all its high-refresh parts.
        // An older queued blank adds a full refresh to every input after a stall.
        const int parts = speed == 1 ? between_parts(settings, window) : 0;
        vulkan.between = parts;
        for (Frame f; handlers.gpu->next_frame(f);) {
            if (speed != 1) {
                if (f.between) continue;
                waiting.clear();
            }
            waiting.push_back(std::move(f));
        }
        static const bool slow_told = SDL_getenv("RUNTIME_SLOW") != nullptr;
        static const auto slow_start = std::chrono::steady_clock::now();
        auto slow_at = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - slow_start).count(); };
        while (!waiting.empty() && waiting.front().number != waiting.back().number) {
            if (slow_told) std::printf("a frame skipped at %.1f s (blank %llu, %zu waiting)\n", slow_at(), (unsigned long long)waiting.front().number, waiting.size());
            waiting.pop_front();
        }
        // without the display's refreshes to wait for, a blank's later
        // pictures each a part of a blank after the one before
        if (!waiting.empty() && waiting.front().part > 0 && !settings.video.vsync) {
            auto due = shown_at + std::chrono::duration<double>(1.0 / (59.83 * std::max(parts, 1)));
            if (std::chrono::steady_clock::now() < due) {
                SDL_Delay(0);
                continue;
            }
        }
        bool fresh = !waiting.empty();
        // A duplicate can occupy the next refresh just before the real
        // picture arrives. Let the display repeat it and keep polling.
        if (!fresh && !overlay.open && (!settings.video.vsync || speed == 1)) {
            SDL_Delay(1);
            continue;
        }
        if (slow_told && !fresh && settings.video.vsync && handlers.vblanks > 0)
            std::printf("nothing new for a refresh at %.1f s (blank %llu)\n", slow_at(), (unsigned long long)handlers.vblanks);
        if (fresh) {
            showing = std::move(waiting.front());
            waiting.pop_front();
            dump.take(showing);
        }
        // Align the game's blanks with the display without keeping a frame in reserve.
        if (speed == 1 && settings.video.vsync && !std::getenv("RUNTIME_NO_DISPLAY_SYNC")) {
            const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
            double hz = mode && mode->refresh_rate > 0 ? mode->refresh_rate : 60.0;
            hz /= std::max(1L, std::lround(hz / 60.0));
            if (std::abs(hz - 59.83) < 1.5 && presenter.paced()) {
                // local: paced, the game's clock set by when its frames come: each
                // a few ms before the refresh takes it (the target grows with how
                // much they wander), none kept in reserve a whole refresh
                static double integral = 0, previous_age = 0, wander = 2, fixed_target = -1;
                static int told = 0;
                static double sum_age = 0, sum_target = 0;
                static int n_age = 0, misses = 0;
                if (fixed_target < 0) fixed_target = SDL_getenv("RUNTIME_PACE_MS") ? std::atof(SDL_getenv("RUNTIME_PACE_MS")) : 0;
                double trim;
                double target = fixed_target > 0 ? fixed_target : std::clamp(5.0 + 2.0 * wander, 6.0, 12.0);
                if (!fresh || display_age > 35) {
                    trim = integral = previous_age = 0;
                    misses++;
                } else {
                    // Measure the last picture after present-wait. Timing the
                    // next one here instead used to budget a whole extra refresh.
                    const double age = display_age > 0 ? display_age : target;
                    if (waiting.empty()) {
                        if (previous_age > 0)
                            wander = 0.98 * wander + 0.02 * std::abs(age - previous_age);
                        previous_age = age;
                    }
                    const double err = age - target; // over 0: it waited longer than it needs
                    // Bound long-term drift so a late frame doesn't push the
                    // next ones through the refresh deadline in the other direction.
                    integral = std::clamp(integral + 0.0000003 * err, -0.00035, 0.00035);
                    trim = -(0.00055 * err + integral);
                    sum_age += age, sum_target += target, n_age++;
                }
                trim = std::clamp(trim, -0.004, 0.004);
                handlers.vblank_ticks.store(uint64_t(double(CPU_CLOCK_HZ) / hz * (1.0 - trim)), std::memory_order_relaxed);
                static const bool tell = SDL_getenv("RUNTIME_LATPROBE") != nullptr;
                if (tell && ++told >= 60) {
                    std::printf("pace age %.1f ms, target %.1f ms, misses %d, trim %.4f\n", n_age ? sum_age / n_age : 0.0,
                                n_age ? sum_target / n_age : 0.0, misses, trim);
                    told = 0, sum_age = 0, sum_target = 0, n_age = 0, misses = 0;
                }
            } else if (std::abs(hz - 59.83) < 1.5) {
                handlers.vblank_ticks.store(uint64_t(double(CPU_CLOCK_HZ) / hz), std::memory_order_relaxed);
            }
        }

        // the screens straight from the GPU, the overlay over them at the
        // window's own size
        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        if (speed != 1 || std::chrono::steady_clock::now() - speed_changed_at < std::chrono::seconds(1)) {
            char label[16];
            std::snprintf(label, sizeof label, "x%u", speed);
            const ImVec2 size = ImGui::CalcTextSize(label);
            const ImVec2 at{(ImGui::GetIO().DisplaySize.x - size.x) * .5f, 18.0f};
            auto *draw = ImGui::GetForegroundDrawList();
            draw->AddRectFilled({at.x - 12, at.y - 5}, {at.x + size.x + 12, at.y + size.y + 5}, IM_COL32(13, 30, 40, 220), 5);
            draw->AddText(at, IM_COL32(172, 245, 215, 255), label);
        }
        bool changed = false;
        overlay.scene = scene_shown ? scene_shown->name + " (" + scene_shown->layout + ")" : "none (panel)";
        overlay.draw(settings, tally.stats, config_file, changed);
        touch.draw(ImGui::GetForegroundDrawList(), float(window_w), float(window_h), !overlay.open);
        // the pointer where the view last shown puts the bottom screen: a
        // ring, filled while it touches
        if (float wx, wy; pointer.shown() && !overlay.open && VulkanPresenter::from_bottom(shown_view, pointer.x, pointer.y, wx, wy)) {
            const float density = SDL_GetWindowPixelDensity(window);
            ImDrawList *draw = ImGui::GetForegroundDrawList();
            ImVec2 at(wx / density, wy / density);
            draw->AddCircle(at, 9, IM_COL32(0, 0, 0, 160), 0, 4);
            draw->AddCircle(at, 9, IM_COL32(255, 255, 255, 255), 0, 2);
            if (pointer.touching) draw->AddCircleFilled(at, 5, IM_COL32(255, 255, 255, 255));
        }
        // the port's UI over the top screen, where the view last shown puts
        // it (in the window's points)
        if (port_ui) {
            std::vector<frontend::PortUi::Box> tops;
            if (ui_up && !overlay.open) {
                const float density = SDL_GetWindowPixelDensity(window);
                for (const VulkanPresenter::Placement &p : shown_view.placements) {
                    if (p.screen != 0 || p.opacity < 0.99f) continue;
                    tops.push_back({p.to[0] / density, p.to[1] / density, p.to[2] / density, p.to[3] / density});
                }
            }
            port_ui->draw(ImGui::GetBackgroundDrawList(), tops);
        }
        ImGui::Render();
        int pw = 0, ph = 0;
        SDL_GetWindowSizeInPixels(window, &pw, &ph);
        VulkanPresenter::View view;
        view.width = uint32_t(pw), view.height = uint32_t(ph);
        view.both = both;
        view.smooth = settings.video.smooth;
        view.top = top_width(settings);
        top_aspect = view.top > 400 ? view.top / 240 : 0;
        if (!cheats_on.empty()) {
            std::lock_guard g(input_lock);
            for (size_t i = 0; i < session.cheats.size(); i++)
                cheats_on[i] = frontend::cheat_on(settings, session.cheats[i].name, session.cheats[i].enabled);
        }
        if (session.decomp) {
            size_t i = 0;
            for (const runtime::DecompOption &option : session.decomp->options) {
                if (!session.decomp->symbols.count(option.symbol)) continue;
                option_words[i++].value = uint32_t(frontend::option_value(settings, option));
            }
        }
        vulkan.top_wide = view.top / 400;
        view.vsync = settings.video.vsync;
#ifdef __APPLE__
        // Keep FIFO with VSync but allow more frames in flight during fast-forward.
        view.pace = speed == 1;
#endif
        view.antialias = settings.video.antialias;
        view.sharpen = settings.video.sharpen;
        // the single screen's panel, sliding in or out in a tenth of a second
        {
            auto at = std::chrono::steady_clock::now();
            float step = std::chrono::duration<float>(at - panel_at).count() / 0.12f;
            panel_at = at;
            panel = std::clamp(panel + (panel_wanted ? step : -step), 0.0f, 1.0f);
        }
        // the layout: the single screen's by the scene, else the setting's
        std::string layout = settings.video.layout;
        if (settings.video.layout == "single") {
            const frontend::Scene *scene = nullptr;
            {
                std::lock_guard g(modules_lock);
                scene = scenes.pick(modules);
            }
            layout = scene ? scene->layout : "panel";
            // the port's UI up (as its code and options ask): the top
            // screen alone, the UI over it
            ui_up = port_ui && port_ui->up(layout);
            if (ui_up) layout = "top";
            if (scene != scene_shown) {
                scene_shown = scene;
                std::fprintf(stderr, "scene: %s (%s)\n", scene ? scene->name.c_str() : "none", layout.c_str());
            }
            // a bottom corner's panel lifted as the scene asks (over a
            // battle's message box)
            frontend::place(view, layout, panel, settings.video.panel_size, settings.video.panel_corner, scene ? scene->lift : 0.0f);
        } else {
            ui_up = false;
            // side by side whatever the scene, the swap its own
            if (layout == "side") frontend::place_side(view, swapped);
        }
        if (swapped && layout != "side") frontend::swap_screens(view);
        // in the window's pixels, eased from the layout before (a swap too:
        // each screen moves to the other's place)
        frontend::in_window(view);
        transition.apply(view, swapped ? layout + " swapped" : layout);
        shown_view = view;
        // the resolution, once it held a moment (a window being resized
        // would make the buffers again at every step)
        if (float want = resolution_scale(settings, both, pw, ph); std::abs(want - scale_wanted) > 0.01f) {
            scale_wanted = want;
            scale_since = std::chrono::steady_clock::now();
        } else if (std::chrono::steady_clock::now() - scale_since > std::chrono::milliseconds(500)) {
            vulkan.scale = scale_wanted;
        }
        // the outlines: "auto" thin once drawn larger than the console's
        // (the game's grow with the resolution, thick)
        {
            const std::string &o = settings.video.outlines;
            const bool thin = o == "thin" || (o == "auto" && vulkan.scale.load() > 1.01f);
            vulkan.outlines = o == "none" ? 2 : thin ? 1 : 0;
        }
        const auto latprobe_before = std::chrono::steady_clock::now();
        presenter.present(fresh ? &showing : nullptr, view,
                          [](VkCommandBuffer cmd) { ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd); }, pump);
        submitted = true;
        if (latprobe && fresh) {
            const double w = latprobe_wall();
            if (w < latprobe_until)
                std::printf("lat fr n=%llu vb=%llu w=%.4f left=%zu pres=%.2f\n", (unsigned long long)showing.number,
                            (unsigned long long)handlers.vblanks, w, waiting.size(),
                            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - latprobe_before).count());
        }
        if (changed) apply();

        auto done = std::chrono::steady_clock::now();
        if (fresh) tally.shown(done), shown_at = done;
        tally.tick(done, showing, system, handlers, vulkan);
    }
    game.join();
    if (!system.error().empty()) std::fprintf(stderr, "stopped: %s\n", system.error().c_str());
    // where the C had nothing, for the next recompile to take in
    if (save_hints(system.interpreted_at, session.exheader, error) < 0) std::fprintf(stderr, "hints: %s\n", error.c_str());
    frontend::save(config_file, settings, error);
    presenter.idle();
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    SDL_Quit();
    return 0;
}

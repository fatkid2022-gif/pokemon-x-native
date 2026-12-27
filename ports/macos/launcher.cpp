// Pokémon X's App launcher. The player and recompiler are sibling executables.
#include "settings.h"
#include "runtime/dump.h"
#include "runtime/loader.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace fs = std::filesystem;
using frontend::Settings;
using frontend::path_of;
using frontend::utf8;
using namespace std::string_literals;

constexpr const char *title_id = "0004000000055D00";
constexpr const char *cxi = "randomized.cxi";
// The SDL framework can spawn a child but may lack its working-directory
// property. The shell sets the directory, then replaces itself with the child.
// Filesystem paths and program arguments are passed only as positional arguments.
constexpr const char *launch_script = R"sh(cd "$1" || exit 125
shift
exec "$@")sh";
constexpr int slot_count = 5;
constexpr const char *choices[]{"Pokémon de départ", "Pokémon sauvages", "Équipes des dresseurs",
                                "Rencontres fixes", "Objets ramassés", "Boutiques spéciales"};
constexpr uint32_t shiny_rates[]{0, 2048, 1024, 512, 256, 128, 100, 64, 32, 16, 10, 8, 4, 2, 1};
constexpr size_t custom_shiny_rate = std::size(shiny_rates);

std::string shiny_label(uint32_t denominator) {
    if (!denominator) return "Original (1 sur 4 096)";
    auto digits = std::to_string(denominator);
    if (digits.size() > 3) digits.insert(digits.size() - 3, " ");
    return "1 sur " + digits;
}

std::optional<uint32_t> parse_shiny_denominator(std::string_view text) {
    uint32_t denominator = 0;
    const auto end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, denominator);
    if (result.ec != std::errc{} || result.ptr != end || denominator < 1 || denominator > 4096) return std::nullopt;
    return denominator;
}

constexpr const char *speed_names[]{"speed_2", "speed_4", "speed_8"};
constexpr const char *speed_labels[]{"×2", "×4", "×8"};
constexpr ImVec4 accent{.59f, .83f, 1.0f, 1.0f};
constexpr ImVec4 muted{.64f, .71f, .80f, 1.0f};
constexpr ImVec4 warning{1.0f, .68f, .63f, 1.0f};

void align_right(float width) {
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, ImGui::GetContentRegionAvail().x - width));
}

bool primary_button(const char *label, float width) {
    ImGui::PushStyleColor(ImGuiCol_Text, {.035f, .085f, .14f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_Button, accent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, {.75f, .90f, 1.0f, 1.0f});
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, {.45f, .72f, .95f, 1.0f});
    const bool clicked = ImGui::Button(label, {width, 38});
    ImGui::PopStyleColor(4);
    return clicked;
}

struct Fonts {
    ImFont *heading;
    ImFont *title;
};

struct Item { const char *value, *label; };
constexpr Item pad_choices[]{
    {"", "Aucun"}, {"back+a", "Select + A"}, {"back+b", "Select + B"}, {"back+x", "Select + X"},
    {"back+y", "Select + Y"}, {"back+leftshoulder", "Select + LB"}, {"back+rightshoulder", "Select + RB"},
    {"back+dpup", "Select + Haut"}, {"back+dpdown", "Select + Bas"}, {"back+dpleft", "Select + Gauche"},
    {"back+dpright", "Select + Droite"}, {"misc1", "Partager"}, {"touchpad", "Pavé tactile"},
    {"paddle1", "Palette 1"}, {"paddle2", "Palette 2"}, {"paddle3", "Palette 3"}, {"paddle4", "Palette 4"},
};

struct Key { const char *name, *label; };
constexpr Key buttons[]{
    {"circle_up", "Stick haut"}, {"circle_down", "Stick bas"}, {"circle_left", "Stick gauche"}, {"circle_right", "Stick droite"},
    {"up", "Croix haut"}, {"down", "Croix bas"}, {"left", "Croix gauche"}, {"right", "Croix droite"},
    {"a", "A"}, {"b", "B"}, {"x", "X"}, {"y", "Y"}, {"l", "L"}, {"r", "R"}, {"start", "Start"}, {"select", "Select"},
};

std::string unique_suffix() {
    return std::to_string(std::chrono::system_clock::now().time_since_epoch().count()) + "-" +
           std::to_string(std::random_device{}());
}

std::string quote_arg(const fs::path &path) {
    std::string result = "\"";
    for (char c : utf8(path)) {
        if (c == '\\' || c == '"') result += '\\';
        result += c;
    }
    return result + '"';
}

bool save_settings(const fs::path &file, const Settings &settings, std::string &error) {
    auto temporary = file;
    temporary += ".tmp";
    if (!frontend::save(temporary, settings, error)) return false;
    std::error_code ec;
    fs::rename(temporary, file, ec);
    if (!ec) return true;
    fs::remove(temporary);
    error = ec.message();
    return false;
}

struct Profile {
    int index;
    std::string name;
    int options = 0;
    uint64_t seed = 0;
    uint32_t shiny_denominator = 0;
};

enum class Task { build, randomize, play };

struct Job {
    SDL_Process *process = nullptr;
    SDL_IOStream *log = nullptr;
    Task task = Task::build;
    fs::path log_file;
    fs::path draft;
    fs::path rom;
    Profile profile{};
    bool cancel = false;
};

struct FileSelection {
    std::mutex lock;
    bool pending = false;
    bool ready = false;
    bool importing = false;
    std::string path;

    static void SDLCALL chosen(void *data, const char *const *files, int) {
        auto &result = *static_cast<FileSelection *>(data);
        std::lock_guard guard(result.lock);
        result.pending = false;
        result.ready = true;
        result.path = files && files[0] ? files[0] : "";
    }
};

class Launcher {
public:
    Launcher(SDL_Window *window, fs::path resources, fs::path data, Fonts fonts)
        : window_(window), resources_(std::move(resources)), data_(std::move(data)), fonts_(fonts) {
        fs::create_directories(data_ / "profiles");
        fs::create_directories(data_ / "library");
        fs::create_directories(data_ / "logs");
        settings_.video.resolution = "1920x1080";
        settings_.video.between = true;
        settings_.video.vsync = true;
        settings_.video.layout = "side";
        settings_.video.fullscreen = true;
        if (!frontend::load(data_ / "player.toml", settings_, error_)) {
            settings_.game.game.clear();
            settings_invalid_ = true;
        }
    }

    bool should_close() const { return close_; }
    void close_requested() {
        if (!job_) close_ = true;
        else if (job_->task != Task::play) cancel();
    }

    void on_event(const SDL_Event &event) {
        if (key_.empty() || event.type != SDL_EVENT_KEY_DOWN || event.key.repeat) return;
        const auto key = event.key.scancode;
        if (key == SDL_SCANCODE_ESCAPE) {
            key_.clear();
            return;
        }
        if (key == SDL_SCANCODE_UNKNOWN || key == SDL_SCANCODE_F1 || key == SDL_SCANCODE_F11 || key == SDL_SCANCODE_TAB) return;
        const char *name = SDL_GetScancodeName(key);
        if (!name || !*name) return;
        auto found = settings_.keys.find(key_);
        for (auto &[id, binding] : settings_.keys) {
            if (id != key_ && binding == name) {
                binding = found->second;
                break;
            }
        }
        found->second = name;
        key_.clear();
        store();
    }

    void advance() {
        poll_job();
        std::string selected;
        bool importing = false;
        {
            std::lock_guard guard(selection_.lock);
            if (selection_.ready) {
                selected = std::move(selection_.path);
                importing = selection_.importing;
                selection_.ready = false;
            }
        }
        if (!selected.empty()) {
            try {
                if (importing) import_save(path_of(selected));
                else select_game(path_of(selected));
            }
            catch (const std::exception &error) { error_ = error.what(); }
        }
    }

    void draw(ImTextureID artwork, ImVec2 display) {
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize(display);
        ImGui::Begin("Pokémon X", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        const float width = std::min(ImGui::GetContentRegionAvail().x, 1040.0f);
        const float left = ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - width) * .5f;
        ImGui::SetCursorPosX(left);
        ImGui::BeginChild("navigation", {width, 56}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        ImGui::AlignTextToFramePadding();
        heading("Pokémon X");
        ImGui::SameLine();
        align_right(220);
        ImGui::BeginDisabled(job_.has_value());
        if (navigation_button("Parties", !preferences_)) { preferences_ = false; editing_ = -1; key_.clear(); }
        ImGui::SameLine();
        if (navigation_button("Réglages", preferences_)) { preferences_ = true; editing_ = -1; }
        ImGui::EndDisabled();
        ImGui::EndChild();
        ImGui::SetCursorPosX(left);
        const char *page = job_ ? "travail" : preferences_ ? "paramètres" : editing_ != -1 ? "profil actif" : "accueil";
        ImGui::BeginChild(page, {width, 0}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        if (!error_.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, warning);
            ImGui::TextWrapped("%s", error_.c_str());
            ImGui::PopStyleColor();
            ImGui::Spacing();
        }
        if (job_) {
            ImGui::BeginChild("progression", {0, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
            heading(job_->task == Task::build ? "Compilation du jeu" :
                    job_->task == Task::randomize ? "Préparation de la partie randomisée" : "Partie en cours");
            if (job_->task != Task::play && ImGui::Button(job_->cancel ? "Annulation en cours" : "Annuler")) cancel();
            ImGui::EndChild();
        } else if (preferences_) {
            draw_settings();
        } else if (!settings_.game_ready()) {
            draw_banner(artwork, "Préparer le jeu", "Choisis ton fichier Pokémon X déchiffré.");
            ImGui::Spacing();
            ImGui::TextWrapped("La première compilation se fait sur ton Mac. Les lancements suivants réutilisent le jeu compilé.");
            ImGui::BeginDisabled(settings_invalid_);
            if (primary_button("Choisir le fichier du jeu", 220)) browse();
            ImGui::EndDisabled();
        } else if (editing_ != -1) {
            draw_editor();
        } else {
            draw_slots(artwork);
        }
        ImGui::EndChild();
        ImGui::End();
    }

private:
    void heading(const char *label, ImFont *font = nullptr) const {
        ImGui::PushFont(font ? font : fonts_.heading);
        ImGui::TextUnformatted(label);
        ImGui::PopFont();
    }

    static bool navigation_button(const char *label, bool selected) {
        ImGui::PushStyleColor(ImGuiCol_Button, selected ? ImVec4{.14f, .24f, .36f, 1} : ImVec4{0, 0, 0, 0});
        ImGui::PushStyleColor(ImGuiCol_Text, selected ? accent : muted);
        const bool clicked = ImGui::Button(label, {104, 38});
        ImGui::PopStyleColor(2);
        return clicked;
    }

    void draw_banner(ImTextureID artwork, const char *title, const char *subtitle) const {
        constexpr float height = 152;
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 top = ImGui::GetCursorScreenPos();
        auto *draw = ImGui::GetWindowDrawList();
        constexpr ImU32 background = IM_COL32(23, 40, 61, 255);
        draw->AddRectFilled(top, {top.x + width, top.y + height}, background, 15);
        if (artwork) {
            const float art_width = width * .50f;
            const ImVec2 start{top.x + width - art_width, top.y};
            constexpr float source_ratio = 400.f / 240.f;
            const float aspect = art_width / height;
            const float u = .5f * (1.f - std::min(1.f, aspect / source_ratio));
            const float v = .5f * (1.f - std::min(1.f, source_ratio / aspect));
            draw->AddImageRounded(artwork, start, {top.x + width, top.y + height}, {u, v}, {1 - u, 1 - v},
                                  IM_COL32(228, 238, 255, 255), 15, ImDrawFlags_RoundCornersRight);
            draw->AddRectFilledMultiColor({start.x - 1, start.y}, {start.x + 82, start.y + height}, background, 0, 0, background);
        }
        ImGui::Dummy({width, height});
        const ImVec2 after = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos({top.x + 25, top.y + 32});
        heading(title, fonts_.title);
        ImGui::SetCursorScreenPos({top.x + 25, top.y + 89});
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width * .5f - 52);
        ImGui::TextColored(muted, "%s", subtitle);
        ImGui::PopTextWrapPos();
        ImGui::SetCursorScreenPos(after);
    }

    fs::path slot_dir(int slot) const { return data_ / "profiles" / ("slot-"s + std::to_string(slot)); }
    fs::path tool(const char *binary) const { return resources_.parent_path() / "MacOS" / binary; }
    fs::path library() const { return data_ / "library" / (title_id + ".dylib"s); }

    bool store() { return save_settings(data_ / "player.toml", settings_, error_); }

    std::optional<Profile> slot(int i) const {
        return read_profile(slot_dir(i), i);
    }

    static std::optional<Profile> read_profile(const fs::path &directory, int i) {
        std::ifstream input(directory / "profile.txt");
        Profile p{i, ""};
        if (!(input >> p.options >> p.seed)) return std::nullopt;
        input.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
        std::getline(input, p.name);
        // Two-line profiles predate the setting. The development build used a roll count on line 3.
        uint32_t rolls;
        if (input >> rolls) {
            std::string denominator;
            if (input >> denominator) p.shiny_denominator = parse_shiny_denominator(denominator).value_or(0);
            else p.shiny_denominator = frontend::shiny_denominator_from_rolls(rolls);
        }
        return p;
    }

    void browse(bool importing = false) {
        {
            std::lock_guard guard(selection_.lock);
            if (selection_.pending) return;
            selection_.pending = true;
            selection_.importing = importing;
        }
        static const SDL_DialogFileFilter filter{"Dump Pokémon X", "3ds;cci;cxi"};
        SDL_ShowOpenFileDialog(FileSelection::chosen, &selection_, window_, importing ? nullptr : &filter,
                               importing ? 0 : 1, nullptr, false);
    }

    static void write_profile(const fs::path &directory, const Profile &p) {
        std::ofstream out(directory / "profile.tmp", std::ios::binary);
        out << p.options << ' ' << p.seed << '\n' << p.name << "\n0\n" << p.shiny_denominator << '\n';
        out.close();
        if (!out) throw std::runtime_error("Impossible d’enregistrer les réglages de la partie.");
        fs::rename(directory / "profile.tmp", directory / "profile.txt");
    }

    void select_game(const fs::path &rom) {
        std::string why;
        std::vector<uint8_t> header, code;
        runtime::ExHeader parsed;
        if (!runtime::find_romfs(rom, why) || !runtime::read_program(rom, header, code, why) ||
            !runtime::parse_exheader(header, parsed, why) || parsed.program_id != 0x0004000000055D00ull)
            throw std::runtime_error("Ce fichier ne contient pas le RomFS déchiffré de Pokémon X.");
        Job work;
        work.task = Task::build;
        work.rom = rom;
        work.log_file = data_ / "logs" / "compilation.log";
        start(std::move(work), {utf8(tool("3dsrecomp")), "build", utf8(rom), utf8(data_ / "library")}, data_);
    }

    bool start(Job work, const std::vector<std::string> &args, const fs::path &cwd) {
        error_.clear();
        auto *log = SDL_IOFromFile(utf8(work.log_file).c_str(), "wb");
        if (!log) {
            error_ = SDL_GetError();
            return false;
        }
        auto props = SDL_CreateProperties();
        std::vector<std::string> command{"/bin/sh", "-c", launch_script, "Pokemon X", utf8(cwd)};
        command.insert(command.end(), args.begin(), args.end());
        std::vector<const char *> argv;
        argv.reserve(command.size() + 1);
        for (const auto &arg : command) argv.push_back(arg.c_str());
        argv.push_back(nullptr);
        auto *env = SDL_CreateEnvironment(true);
        const auto compiler = resources_ / "zig" / "zig";
        if (work.task == Task::build && fs::is_regular_file(compiler)) {
            const auto cc = quote_arg(compiler) + " cc -target aarch64-macos.15.0";
            SDL_SetEnvironmentVariable(env, "CC", cc.c_str(), true);
        }
        if (work.task == Task::play) {
            const auto loader = utf8(resources_.parent_path() / "Frameworks" / "libvulkan.1.dylib");
            const auto driver = utf8(resources_ / "MoltenVK_icd.json");
            const auto icon = utf8(resources_ / "dock-icon.png");
            SDL_SetEnvironmentVariable(env, "SDL_VULKAN_LIBRARY", loader.c_str(), true);
            SDL_SetEnvironmentVariable(env, "VK_DRIVER_FILES", driver.c_str(), true);
            SDL_SetEnvironmentVariable(env, "RUNTIME_APP_ICON", icon.c_str(), true);
        }
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
        SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
        SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, log);
        SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
        work.process = SDL_CreateProcessWithProperties(props);
        SDL_DestroyEnvironment(env);
        SDL_DestroyProperties(props);
        if (!work.process) {
            error_ = SDL_GetError();
            SDL_CloseIO(log);
            return false;
        }
        work.log = log;
        job_ = std::move(work);
        return true;
    }

    void cancel() {
        if (job_ && !job_->cancel) {
            job_->cancel = SDL_KillProcess(job_->process, true);
        }
    }

    void cleanup_draft(const fs::path &draft) const {
        if (draft.parent_path() != data_ / "profiles" || !draft.filename().string().starts_with(".draft-")) return;
        std::error_code ec;
        fs::remove_all(draft, ec);
    }

    void poll_job() {
        if (!job_) return;
        int exit_code = 0;
        if (!SDL_WaitProcess(job_->process, false, &exit_code)) return;
        auto finished = std::exchange(job_, std::nullopt).value();
        SDL_DestroyProcess(finished.process);
        SDL_CloseIO(finished.log);
        if (finished.task == Task::play) SDL_ShowWindow(window_), SDL_RaiseWindow(window_);
        try {
            if (finished.cancel) {
                if (!finished.draft.empty()) cleanup_draft(finished.draft);
                return;
            }
            if (exit_code != 0) throw std::runtime_error("Le programme s’est arrêté. Journal dans " + utf8(finished.log_file));
            if (finished.task == Task::build) {
                if (!fs::is_regular_file(library())) throw std::runtime_error("Le fichier compilé de Pokémon X est introuvable.");
                settings_.game.game = utf8(finished.rom);
                settings_.game.library = utf8(library());
                settings_.game.user = utf8(data_ / "user");
                store();
            } else if (finished.task == Task::randomize) {
                std::string why;
                if (!runtime::find_romfs(finished.draft / cxi, why))
                    throw std::runtime_error("L’image randomisée n’a pas été générée correctement.");
                std::error_code ec;
                fs::remove_all(finished.draft / "engine", ec);
                fs::rename(finished.draft, slot_dir(finished.profile.index));
                editing_ = -1;
                play(finished.profile);
            }
        } catch (const std::exception &err) {
            if (!finished.draft.empty()) cleanup_draft(finished.draft);
            error_ = err.what();
        }
    }

    void play(const Profile &profile) {
        auto settings = settings_;
        const auto directory = slot_dir(profile.index);
        settings.game.user = utf8(directory / "user");
        settings.game.shiny_denominator = profile.shiny_denominator;
        if (profile.options) {
            if (!fs::is_regular_file(directory / cxi)) throw std::runtime_error("L’image randomisée manque pour cette partie.");
            settings.game.game = utf8(directory / cxi);
        }
        const auto config = directory / "player.toml";
        if (!save_settings(config, settings, error_)) return;
        Job work;
        work.task = Task::play;
        work.log_file = data_ / "logs" / "jeu.log";
        if (start(std::move(work), {utf8(tool("player")), "--config", utf8(config)}, data_))
            SDL_HideWindow(window_);
    }

    void create(Profile profile) {
        const auto draft = data_ / "profiles" / (".draft-" + unique_suffix());
        fs::create_directory(draft);
        try {
            if (profile.options) {
                auto rom = path_of(settings_.game.game);
                if (fs::space(data_).available < fs::file_size(rom) + 256ull * 1024 * 1024)
                    throw std::runtime_error("Libère de la place pour créer cette partie randomisée.");
                std::random_device random;
                profile.seed = (uint64_t(random()) << 31 | (random() & 0x7fffffffu));
            }
            write_profile(draft, profile);
            if (profile.options == 0) {
                fs::rename(draft, slot_dir(profile.index));
                editing_ = -1;
                play(profile);
                return;
            }
            auto engine = draft / "engine";
            fs::create_directory(engine);
            const auto zx = resources_ / "randomizer";
            for (const char *name : {"XYRandomizer.jar", "PokeRandoZX.jar"})
                fs::copy_file(zx / name, engine / name);
            const auto classpath = utf8(engine / "XYRandomizer.jar") + ":" + utf8(engine / "PokeRandoZX.jar");
            Job work;
            work.task = Task::randomize;
            work.profile = profile;
            work.draft = draft;
            work.log_file = data_ / "logs" / "randomizer.log";
            if (!start(std::move(work), {utf8(zx / "java/bin/java"), "-Xmx3072m", "-Djava.awt.headless=true",
                        "-cp", classpath, "XYRandomizer", settings_.game.game, utf8(draft / cxi),
                        utf8(draft / "randomizer.log"), std::to_string(profile.options), std::to_string(profile.seed)}, engine))
                cleanup_draft(draft);
        } catch (...) {
            cleanup_draft(draft);
            throw;
        }
    }

    void import_save(const fs::path &file) {
        int free = 1;
        while (free <= slot_count && fs::exists(slot_dir(free))) ++free;
        if (free > slot_count) throw std::runtime_error("Les cinq emplacements sont occupés.");
        std::ifstream input(file, std::ios::binary | std::ios::ate);
        std::array<char, 4> footer{};
        if (!input || input.tellg() != 0x65600)
            throw std::runtime_error("Choisis un fichier main de Pokémon X ou Y.");
        input.seekg(-0x1F0, std::ios::end);
        input.read(footer.data(), footer.size());
        if (!input || std::string(footer.data(), footer.size()) != "FEEB")
            throw std::runtime_error("Cette sauvegarde n’est pas encore utilisable.");

        const auto old_save_dir = file.parent_path().parent_path();
        const auto old_slot = old_save_dir.parent_path().parent_path();
        const auto old_image = old_slot / cxi;
        Profile profile{free, "Partie importée"};
        const auto old_profile = read_profile(old_slot, free);
        if (old_profile) profile.shiny_denominator = old_profile->shiny_denominator;
        const auto draft = data_ / "profiles" / (".draft-" + unique_suffix());
        fs::create_directory(draft);
        try {
            const auto saves = draft / "user" / "savedata";
            fs::create_directories(saves / title_id);
            fs::copy_file(file, saves / title_id / "main");
            const auto format = old_save_dir / (title_id + ".format"s);
            if (fs::is_regular_file(format)) fs::copy_file(format, saves / format.filename());
            if (fs::is_regular_file(old_image)) {
                std::string why;
                if (!runtime::find_romfs(old_image, why))
                    throw std::runtime_error("L’image randomisée de la sauvegarde est illisible.");
                fs::copy_file(old_image, draft / cxi);
                // The exact pre-generated image keeps the original tirage.
                profile.options = old_profile && old_profile->options ? old_profile->options : 1;
                if (old_profile) profile.seed = old_profile->seed;
            }
            write_profile(draft, profile);
            fs::rename(draft, slot_dir(free));
        } catch (...) {
            cleanup_draft(draft);
            throw;
        }
    }

    void draw_slots(ImTextureID artwork) {
        int free_slot = 0;
        std::vector<Profile> profiles;
        for (int i = 1; i <= slot_count; ++i) {
            if (auto profile = slot(i)) profiles.push_back(std::move(*profile));
            else if (!free_slot && !fs::exists(slot_dir(i))) free_slot = i;
        }

        const auto count = profiles.size();
        const auto capacity = std::to_string(count) + (count > 1 ? " parties sur " : " partie sur ") + std::to_string(slot_count);
        draw_banner(artwork, "Tes parties", capacity.c_str());
        ImGui::Spacing();
        ImGui::AlignTextToFramePadding();
        heading("Sauvegardes");
        if (free_slot) {
            ImGui::SameLine();
            align_right(366);
            if (ImGui::Button("Importer une sauvegarde", {188, 38})) browse(true);
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_Text, accent);
            if (ImGui::Button("Nouvelle partie", {166, 38})) edit({free_slot, "Partie " + std::to_string(free_slot)}, true);
            ImGui::PopStyleColor();
        }
        if (profiles.empty()) ImGui::TextColored(muted, "Aucune partie enregistrée.");
        for (const auto &profile : profiles) {
            ImGui::PushID(profile.index);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16, 11});
            ImGui::BeginChild("profil", {0, 74}, ImGuiChildFlags_Borders,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
            ImGui::PopStyleVar();
            if (ImGui::BeginTable("actions", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoPadOuterX)) {
                ImGui::TableSetupColumn("Partie", ImGuiTableColumnFlags_WidthStretch);
                ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 202);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(profile.name.c_str());
                if (ImGui::IsItemHovered() && ImGui::CalcTextSize(profile.name.c_str()).x > ImGui::GetContentRegionAvail().x)
                    ImGui::SetTooltip("%s", profile.name.c_str());
                const char *mode = profile.options ? "Randomisée" : "Classique";
                ImGui::TextColored(muted, "%s · Shiny %s", mode, shiny_label(profile.shiny_denominator).c_str());
                ImGui::TableNextColumn();
                align_right(202);
                if (ImGui::Button("Gérer", {82, 38})) edit(profile, false);
                ImGui::SameLine();
                if (primary_button("Jouer", 108)) play(profile);
                ImGui::EndTable();
            }
            ImGui::EndChild();
            ImGui::PopID();
        }
    }

    void edit(const Profile &profile, bool create) {
        editing_ = profile.index;
        creating_ = create;
        confirming_ = false;
        std::snprintf(name_.data(), name_.size(), "%s", profile.name.c_str());
        std::fill(options_.begin(), options_.end(), false);
        const auto preset = std::find(std::begin(shiny_rates), std::end(shiny_rates), profile.shiny_denominator);
        shiny_rate_ = size_t(preset - std::begin(shiny_rates));
        focus_shiny_ = false;
        std::snprintf(custom_shiny_.data(), custom_shiny_.size(), "%u",
                      profile.shiny_denominator ? profile.shiny_denominator : 4096u);
    }

    std::optional<uint32_t> draw_shiny_rate() {
        const auto label = [](size_t index) -> std::string {
            return index == custom_shiny_rate ? "Personnalisé" : shiny_label(shiny_rates[index]);
        };
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("Taux de shiny");
        ImGui::SameLine();
        const bool custom = shiny_rate_ == custom_shiny_rate;
        ImGui::SetNextItemWidth(custom ? -175.0f : -1.0f);
        if (ImGui::BeginCombo("##shiny", label(shiny_rate_).c_str(), ImGuiComboFlags_HeightLarge)) {
            for (size_t i = 0; i <= custom_shiny_rate; ++i) {
                const bool selected = i == shiny_rate_;
                if (ImGui::Selectable(label(i).c_str(), selected)) shiny_rate_ = i;
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        if (shiny_rate_ != custom_shiny_rate) return shiny_rates[shiny_rate_];
        if (!custom) {
            // The input gets space beside the combo on the next frame.
            focus_shiny_ = true;
            return std::nullopt;
        }
        ImGui::SameLine();
        ImGui::TextUnformatted("1 sur");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1);
        if (std::exchange(focus_shiny_, false)) ImGui::SetKeyboardFocusHere();
        ImGui::InputTextWithHint("##shiny_n", "1 à 4 096", custom_shiny_.data(), custom_shiny_.size(),
                                 ImGuiInputTextFlags_AutoSelectAll);
        const auto denominator = parse_shiny_denominator(custom_shiny_.data());
        if (!denominator) ImGui::TextColored(warning, "Entre un nombre entier de 1 à 4 096, sans espaces.");
        return denominator;
    }

    void draw_editor() {
        auto current = slot(editing_);
        if (!creating_ && !current) {
            editing_ = -1;
            error_ = "Cette partie est introuvable.";
            return;
        }
        const float width = std::min(ImGui::GetContentRegionAvail().x, 650.0f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (ImGui::GetContentRegionAvail().x - width) * .5f);
        ImGui::BeginChild("édition", {width, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        if (confirming_) {
            heading("Archiver la partie");
            ImGui::TextWrapped("« %s » sera retirée de la liste des parties.", current->name.c_str());
            ImGui::TextWrapped("La partie sera déplacée dans les archives locales.");
            align_right(228);
            if (ImGui::Button("Annuler", {96, 38})) confirming_ = false;
            ImGui::SameLine();
            if (primary_button("Archiver", 120)) {
                auto archive = data_ / "profiles" / "archives";
                fs::create_directories(archive);
                fs::rename(slot_dir(editing_), archive / ("partie-" + unique_suffix()));
                editing_ = -1;
            }
            ImGui::EndChild();
            return;
        }
        heading(creating_ ? "Nouvelle partie" : "Gérer la partie");
        ImGui::Spacing();
        ImGui::TextUnformatted("Nom de la partie");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##nom", name_.data(), name_.size());
        int flags = 0;
        if (creating_) {
            ImGui::Spacing();
            ImGui::SeparatorText("Randomisation");
            if (ImGui::BeginTable("options", 2, ImGuiTableFlags_SizingStretchSame)) {
                for (int i = 0; i < int(options_.size()); ++i) {
                    ImGui::TableNextColumn();
                    ImGui::Checkbox(choices[i], &options_[i]);
                    if (options_[i]) flags |= 1 << i;
                }
                ImGui::EndTable();
            }
            ImGui::TextWrapped(flags ? "Objets clés et CS conservés. Environ 1,7 Go sur le disque." :
                               "Sans option, la partie sera classique.");
        }
        ImGui::Spacing();
        const auto shiny_denominator = draw_shiny_rate();
        ImGui::Spacing();
        if (!creating_) {
            ImGui::PushStyleColor(ImGuiCol_Text, warning);
            if (ImGui::Button("Archiver", {104, 38})) confirming_ = true;
            ImGui::PopStyleColor();
            ImGui::SameLine();
        }
        align_right(252);
        if (ImGui::Button("Annuler", {96, 38})) editing_ = -1;
        ImGui::SameLine();
        ImGui::BeginDisabled(!shiny_denominator);
        const bool submit = primary_button(creating_ ? "Créer et jouer" : "Enregistrer", 144);
        ImGui::EndDisabled();
        if (submit && shiny_denominator) {
            std::string name = name_.data();
            if (name.find_first_of("\r\n\t") != std::string::npos) {
                error_ = "Entre un nom sur une seule ligne.";
                ImGui::EndChild();
                return;
            }
            auto first = name.find_first_not_of(' ');
            if (first == std::string::npos) {
                error_ = "Entre un nom de partie.";
                ImGui::EndChild();
                return;
            }
            name = name.substr(first, name.find_last_not_of(' ') - first + 1);
            if (creating_) create({editing_, name, flags, 0, *shiny_denominator});
            else {
                current->name = name;
                current->shiny_denominator = *shiny_denominator;
                write_profile(slot_dir(editing_), *current);
                editing_ = -1;
            }
        }
        ImGui::EndChild();
    }

    void key_button(const char *name) {
        ImGui::PushID(name);
        if (ImGui::Button(key_ == name ? "Appuie sur une touche" : settings_.keys.at(name).c_str(), {-1, 33})) key_ = name;
        ImGui::PopID();
    }

    void draw_settings() {
        heading("Réglages du jeu", fonts_.title);
        ImGui::Spacing();
        ImGui::BeginChild("réglages", {0, 0}, ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
        if (ImGui::BeginTabBar("rubriques")) {
            if (ImGui::BeginTabItem("Affichage")) {
                ImGui::Spacing();
                draw_display_settings();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Accélération")) {
                ImGui::Spacing();
                draw_speed_settings();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("Commandes 3DS")) {
                ImGui::Spacing();
                draw_controls_settings();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }
        ImGui::EndChild();
    }

    void draw_display_settings() {
        key_.clear();
        bool changed = false;
        if (ImGui::BeginTable("vidéo", 2, ImGuiTableFlags_SizingStretchSame)) {
            ImGui::TableNextColumn();
            heading("Cadence");
            ImGui::TableNextColumn();
            heading("Résolution");
            ImGui::TableNextColumn();
            if (ImGui::RadioButton("30 FPS", !settings_.video.between)) settings_.video.between = false, changed = true;
            if (ImGui::RadioButton("60 FPS", settings_.video.between)) settings_.video.between = true, changed = true;
            ImGui::TableNextColumn();
            if (ImGui::RadioButton("Native", settings_.video.resolution == "native")) settings_.video.resolution = "native", changed = true;
            if (ImGui::RadioButton("1080p", settings_.video.resolution == "1920x1080")) settings_.video.resolution = "1920x1080", changed = true;
            ImGui::EndTable();
        }
        ImGui::Separator();
        changed |= ImGui::Checkbox("Synchronisation verticale (VSync)", &settings_.video.vsync);
        ImGui::TextColored(muted, "Désactive la VSync pour réduire le délai si les commandes semblent lentes.");
        ImGui::TextColored(muted, "Réactive-la si l’image se déchire.");
        if (changed) store();
    }

    void draw_speed_settings() {
        bool changed = false;
        if (ImGui::BeginTable("vitesse", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            ImGui::TableSetupColumn("Vitesse", ImGuiTableColumnFlags_WidthStretch, .5f);
            ImGui::TableSetupColumn("Clavier", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableSetupColumn("Manette", ImGuiTableColumnFlags_WidthStretch, 1);
            ImGui::TableHeadersRow();
            for (int i = 0; i < 3; ++i) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(speed_labels[i]);
                ImGui::TableNextColumn(); key_button(speed_names[i]);
                ImGui::TableNextColumn();
                auto &binding = settings_.pad[speed_names[i]];
                auto selected = std::find_if(std::begin(pad_choices), std::end(pad_choices),
                                             [&](const Item &item) { return item.value == binding; });
                ImGui::PushID(i);
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::BeginCombo("##pad", selected != std::end(pad_choices) ? selected->label : "Personnalisé")) {
                    for (auto choice : pad_choices) {
                        if (!ImGui::Selectable(choice.label, choice.value == binding)) continue;
                        if (*choice.value)
                            for (auto other : speed_names)
                                if (other != speed_names[i] && settings_.pad[other] == choice.value)
                                    settings_.pad[other] = binding;
                        binding = choice.value;
                        changed = true;
                    }
                    ImGui::EndCombo();
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::TextColored(muted, "Répète le raccourci actif pour revenir à ×1. Son à vitesse normale en ×2 et ×4.");
        if (changed) store();
    }

    void draw_controls_settings() {
        if (ImGui::BeginTable("commandes", 4, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_RowBg)) {
            for (size_t i = 0; i < std::size(buttons); ++i) {
                if (i % 2 == 0) ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(buttons[i].label);
                ImGui::TableNextColumn(); key_button(buttons[i].name);
            }
            ImGui::EndTable();
        }
        ImGui::TextColored(muted, "Clique sur l’écran du bas pour utiliser l’écran tactile.");
    }

    SDL_Window *window_;
    fs::path resources_, data_;
    Fonts fonts_;
    Settings settings_;
    FileSelection selection_;
    std::optional<Job> job_;
    std::string error_, key_;
    std::array<char, 112> name_{};
    std::array<bool, 6> options_{};
    size_t shiny_rate_ = 0;
    std::array<char, 64> custom_shiny_{};
    bool focus_shiny_ = false;
    int editing_ = -1;
    bool close_ = false, preferences_ = false, creating_ = false, confirming_ = false, settings_invalid_ = false;
};

SDL_Texture *load_art(SDL_Renderer *renderer, const fs::path &file) {
    auto *surface = SDL_LoadBMP(utf8(file).c_str());
    if (!surface) return nullptr;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_DestroySurface(surface);
    return texture;
}

} // namespace

int main(int, char **) {
    SDL_SetAppMetadata("Pokémon X", "1.0.7", "local.bergamota.pokemon-x");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return 1;
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Pokémon X", 1050, 742,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Pokémon X", SDL_GetError(), nullptr);
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, 760, 520);
    SDL_SetRenderVSync(renderer, 1);
    const char *base = SDL_GetBasePath();
    if (!base) return 1;
    auto res = path_of(base);
    if (!res.has_filename()) res = res.parent_path();
    char *pref = SDL_GetPrefPath("Bergamota", "Pokémon X");
    if (!pref) return 1;
    auto data = path_of(pref);
    SDL_free(pref);
    if (auto *icon = SDL_LoadPNG(utf8(res / "dock-icon.png").c_str())) {
        SDL_SetWindowIcon(window, icon);
        SDL_DestroySurface(icon);
    }
    auto *art = load_art(renderer, res / "kalos.bmp");
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    const auto font_path = res / "Nunito-SemiBold.ttf";
    Fonts fonts{};
    if (fs::is_regular_file(font_path)) {
        const auto font = utf8(font_path);
        io.Fonts->AddFontFromFileTTF(font.c_str(), 17.0f);
        fonts = {io.Fonts->AddFontFromFileTTF(font.c_str(), 24.0f), io.Fonts->AddFontFromFileTTF(font.c_str(), 38.0f)};
    }
    auto &style = ImGui::GetStyle();
    style.WindowPadding = {28, 22};
    style.FramePadding = {12, 8};
    style.FrameRounding = 8;
    style.ChildRounding = 12;
    style.TabRounding = 8;
    style.ItemSpacing = {12, 9};
    style.CellPadding = {8, 6};
    style.Colors[ImGuiCol_Text] = {.93f, .96f, 1, 1};
    style.Colors[ImGuiCol_TextDisabled] = muted;
    style.Colors[ImGuiCol_WindowBg] = {.045f, .07f, .11f, 1};
    style.Colors[ImGuiCol_ChildBg] = {.073f, .115f, .172f, 1};
    style.Colors[ImGuiCol_Border] = {.14f, .21f, .29f, 1};
    style.Colors[ImGuiCol_Button] = {.13f, .20f, .29f, 1};
    style.Colors[ImGuiCol_ButtonHovered] = {.20f, .31f, .43f, 1};
    style.Colors[ImGuiCol_ButtonActive] = {.25f, .38f, .55f, 1};
    style.Colors[ImGuiCol_FrameBg] = {.10f, .16f, .24f, 1};
    style.Colors[ImGuiCol_FrameBgHovered] = style.Colors[ImGuiCol_ButtonHovered];
    style.Colors[ImGuiCol_CheckMark] = accent;
    style.Colors[ImGuiCol_Tab] = style.Colors[ImGuiCol_Button];
    style.Colors[ImGuiCol_TabHovered] = style.Colors[ImGuiCol_ButtonHovered];
    style.Colors[ImGuiCol_TabSelected] = {.18f, .29f, .43f, 1};
    style.Colors[ImGuiCol_TableHeaderBg] = {.11f, .17f, .25f, 1};
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);
    int status = 0;
    try {
        Launcher app(window, res, data, fonts);
        while (!app.should_close()) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {
                if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
                    app.close_requested();
                ImGui_ImplSDL3_ProcessEvent(&event);
                app.on_event(event);
            }
            app.advance();
            if (SDL_GetWindowFlags(window) & SDL_WINDOW_HIDDEN) {
                SDL_Delay(16);
                continue;
            }
            ImGui_ImplSDLRenderer3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();
            app.draw(ImTextureID(reinterpret_cast<uintptr_t>(art)), io.DisplaySize);
            ImGui::Render();
            SDL_SetRenderScale(renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
            SDL_SetRenderDrawColor(renderer, 12, 23, 34, 255);
            SDL_RenderClear(renderer);
            ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
            SDL_RenderPresent(renderer);
        }
    } catch (const std::exception &error) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Pokémon X", error.what(), window);
        status = 1;
    }
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    if (art) SDL_DestroyTexture(art);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return status;
}

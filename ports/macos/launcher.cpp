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
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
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
constexpr const char *speed_names[]{"speed_2", "speed_4", "speed_8"};
constexpr const char *speed_labels[]{"×2", "×4", "×8"};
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
    Launcher(SDL_Window *window, fs::path resources, fs::path data)
        : window_(window), resources_(std::move(resources)), data_(std::move(data)) {
        fs::create_directories(data_ / "profiles");
        fs::create_directories(data_ / "library");
        fs::create_directories(data_ / "logs");
        settings_.video.resolution = "1920x1080";
        settings_.video.between = true;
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
        ImGui::TextUnformatted("Pokémon X");
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(160.0f, display.x * .50f - 115.0f));
        ImGui::BeginDisabled(job_.has_value());
        if (ImGui::Button("Parties", {100, 34})) { preferences_ = false; key_.clear(); }
        ImGui::SameLine();
        if (ImGui::Button("Paramètres", {112, 34})) { preferences_ = true; editing_ = -1; }
        ImGui::EndDisabled();
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        if (!error_.empty()) ImGui::TextColored({1, .72f, .66f, 1}, "%s", error_.c_str());
        if (job_) {
            ImGui::TextUnformatted(job_->task == Task::build ? "Compilation du jeu pour Apple Silicon" :
                                   job_->task == Task::randomize ? "Préparation de la partie randomisée" : "Partie en cours");
            if (job_->task != Task::play && ImGui::Button("Annuler")) cancel();
        } else if (preferences_) {
            draw_settings();
        } else {
            const float panel_width = std::min(display.x * .47f, 475.0f);
            ImGui::BeginChild("parties", {panel_width, 0}, ImGuiChildFlags_None);
            if (!settings_.game_ready()) {
                ImGui::TextUnformatted("Choisis le dump déchiffré de ton Pokémon X.");
                ImGui::TextWrapped("La première compilation se fait sur ton Mac. Les lancements suivants réutilisent le résultat.");
                ImGui::Spacing();
                ImGui::BeginDisabled(settings_invalid_);
                if (ImGui::Button("Choisir Pokémon X", {175, 34})) browse();
                ImGui::EndDisabled();
            } else if (editing_ != -1) {
                draw_editor();
            } else {
                draw_slots();
            }
            ImGui::EndChild();
            ImGui::SameLine();
            ImGui::BeginChild("kalos", {0, 0}, ImGuiChildFlags_None);
            const auto avail = ImGui::GetContentRegionAvail();
            if (artwork && avail.x > 0 && avail.y > 0) {
                const float source_ratio = 400.0f / 240.0f;
                const float visible = std::min(1.0f, avail.x / avail.y / source_ratio);
                const auto top = ImGui::GetCursorScreenPos();
                auto *draw = ImGui::GetWindowDrawList();
                draw->AddImageRounded(artwork, top, {top.x + avail.x, top.y + avail.y},
                                      {(.999f - visible) * .5f, 0}, {(.999f + visible) * .5f, 1},
                                      IM_COL32_WHITE, 12);
            }
            ImGui::EndChild();
        }
        ImGui::End();
    }

private:
    fs::path slot_dir(int slot) const { return data_ / "profiles" / ("slot-"s + std::to_string(slot)); }
    fs::path tool(const char *binary) const { return resources_.parent_path() / "MacOS" / binary; }
    fs::path library() const { return data_ / "library" / (title_id + ".dylib"s); }

    bool store() { return save_settings(data_ / "player.toml", settings_, error_); }

    std::optional<Profile> slot(int i) const {
        std::ifstream input(slot_dir(i) / "profile.txt");
        Profile p{i, ""};
        if (!(input >> p.options >> p.seed)) return std::nullopt;
        input.ignore(1);
        std::getline(input, p.name);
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
        out << p.options << ' ' << p.seed << '\n' << p.name << '\n';
        out.close();
        if (!out) throw std::runtime_error("Impossible d’enregistrer le nom de la partie.");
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
                profile.options = 1;
            }
            write_profile(draft, profile);
            fs::rename(draft, slot_dir(free));
        } catch (...) {
            cleanup_draft(draft);
            throw;
        }
    }

    void draw_slots() {
        ImGui::TextUnformatted("Choisis ta partie");
        ImGui::Spacing();
        int free = 0;
        for (int i = 1; i <= slot_count; ++i) {
            auto profile = slot(i);
            if (!profile) {
                if (!free && !fs::exists(slot_dir(i))) free = i;
                continue;
            }
            ImGui::PushID(i);
            ImGui::BeginChild("profil", {0, 62}, ImGuiChildFlags_Borders);
            ImGui::TextUnformatted(profile->name.c_str());
            if (profile->options) ImGui::TextDisabled("Partie randomisée");
            ImGui::SameLine(std::max(160.0f, ImGui::GetContentRegionMax().x - 164.0f));
            if (ImGui::Button("Jouer", {76, 29})) play(*profile);
            ImGui::SameLine();
            if (ImGui::Button("Gérer", {68, 29})) edit(*profile, false);
            ImGui::EndChild();
            ImGui::PopID();
        }
        if (free) {
            if (ImGui::Button("Nouvelle partie", {150, 34}))
                edit({free, "Partie " + std::to_string(free)}, true);
            ImGui::SameLine();
            if (ImGui::Button("Importer une sauvegarde", {197, 34})) browse(true);
        }
        if (!free) ImGui::TextDisabled("Les cinq emplacements sont occupés.");
    }

    void edit(const Profile &profile, bool create) {
        editing_ = profile.index;
        creating_ = create;
        confirming_ = false;
        std::snprintf(name_.data(), name_.size(), "%s", profile.name.c_str());
        std::fill(options_.begin(), options_.end(), false);
    }

    void draw_editor() {
        auto current = slot(editing_);
        if (!creating_ && !current) {
            editing_ = -1;
            error_ = "Cette partie est introuvable.";
            return;
        }
        if (confirming_) {
            ImGui::Text("Supprimer « %s » ?", current->name.c_str());
            ImGui::TextWrapped("La partie sera déplacée dans les archives locales.");
            if (ImGui::Button("Confirmer")) {
                auto archive = data_ / "profiles" / "archives";
                fs::create_directories(archive);
                fs::rename(slot_dir(editing_), archive / ("partie-" + unique_suffix()));
                editing_ = -1;
            }
            ImGui::SameLine();
            if (ImGui::Button("Annuler")) confirming_ = false;
            return;
        }
        ImGui::TextUnformatted(creating_ ? "Nouvelle partie" : "Gérer la partie");
        ImGui::TextUnformatted("Nom de la partie");
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##nom", name_.data(), name_.size());
        int flags = 0;
        if (creating_) {
            ImGui::Spacing();
            ImGui::TextUnformatted("À randomiser");
            for (int i = 0; i < int(options_.size()); ++i) {
                ImGui::Checkbox(choices[i], &options_[i]);
                if (options_[i]) flags |= 1 << i;
            }
            ImGui::TextWrapped(flags ? "Objets clés et CS conservés. Environ 1,7 Go sur le disque." :
                               "Laisse les cases décochées pour jouer en classique.");
        }
        if (ImGui::Button(creating_ ? "Créer et jouer" : "Enregistrer")) {
            std::string name = name_.data();
            if (name.find_first_of("\r\n\t") != std::string::npos) {
                error_ = "Entre un nom sur une seule ligne.";
                return;
            }
            auto first = name.find_first_not_of(' ');
            if (first == std::string::npos) { error_ = "Entre un nom de partie."; return; }
            name = name.substr(first, name.find_last_not_of(' ') - first + 1);
            if (creating_) create({editing_, name, flags});
            else {
                current->name = name;
                write_profile(slot_dir(editing_), *current);
                editing_ = -1;
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Annuler")) editing_ = -1;
        if (!creating_) {
            ImGui::SameLine();
            if (ImGui::Button("Supprimer")) confirming_ = true;
        }
    }

    void key_button(const char *name) {
        ImGui::PushID(name);
        if (ImGui::Button(key_ == name ? "En attente" : settings_.keys.at(name).c_str(), {100, 0})) key_ = name;
        ImGui::PopID();
    }

    void draw_settings() {
        ImGui::BeginChild("settings");
        ImGui::TextUnformatted("Affichage");
        bool changed = ImGui::RadioButton("30 FPS", !settings_.video.between);
        if (changed) settings_.video.between = false;
        ImGui::SameLine();
        if (ImGui::RadioButton("60 FPS", settings_.video.between)) settings_.video.between = true, changed = true;
        if (ImGui::RadioButton("Native", settings_.video.resolution == "native")) settings_.video.resolution = "native", changed = true;
        ImGui::SameLine();
        if (ImGui::RadioButton("1080p", settings_.video.resolution == "1920x1080")) settings_.video.resolution = "1920x1080", changed = true;
        ImGui::Separator();
        ImGui::TextUnformatted("Accélération");
        ImGui::TextDisabled("Répète le raccourci actif pour revenir à ×1. Le son reste actif à ×2.");
        if (ImGui::BeginTable("vitesse", 3, ImGuiTableFlags_SizingFixedFit)) {
            ImGui::TableSetupColumn("Vitesse", 0, 80);
            ImGui::TableSetupColumn("Clavier", 0, 120);
            ImGui::TableSetupColumn("Manette", 0, 168);
            ImGui::TableHeadersRow();
            for (int i = 0; i < 3; ++i) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(speed_labels[i]);
                ImGui::TableNextColumn(); key_button(speed_names[i]);
                ImGui::TableNextColumn();
                auto &binding = settings_.pad[speed_names[i]];
                auto selected = std::find_if(std::begin(pad_choices), std::end(pad_choices),
                                             [&](const Item &item) { return item.value == binding; });
                ImGui::PushID(i);
                ImGui::SetNextItemWidth(160);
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
        ImGui::Separator();
        ImGui::TextUnformatted("Commandes 3DS");
        if (ImGui::BeginTable("commandes", 4, ImGuiTableFlags_SizingFixedFit)) {
            for (size_t i = 0; i < std::size(buttons); ++i) {
                if (i % 2 == 0) ImGui::TableNextRow();
                ImGui::TableNextColumn(); ImGui::TextUnformatted(buttons[i].label);
                ImGui::TableNextColumn(); key_button(buttons[i].name);
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("Clique sur l’écran du bas pour utiliser l’écran tactile.");
        ImGui::EndChild();
        if (changed) store();
    }

    SDL_Window *window_;
    fs::path resources_, data_;
    Settings settings_;
    FileSelection selection_;
    std::optional<Job> job_;
    std::string error_, key_;
    std::array<char, 112> name_{};
    std::array<bool, 6> options_{};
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
    SDL_SetAppMetadata("Pokémon X", "1.0.3", "local.bergamota.pokemon-x");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) return 1;
    SDL_Window *window = nullptr;
    SDL_Renderer *renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("Pokémon X", 1050, 660,
                                     SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY, &window, &renderer)) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Pokémon X", SDL_GetError(), nullptr);
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, 830, 530);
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
    io.Fonts->AddFontFromFileTTF(utf8(res / "Nunito-SemiBold.ttf").c_str(), 17.0f);
    auto &style = ImGui::GetStyle();
    style.WindowPadding = {21, 17};
    style.FramePadding = {12, 6};
    style.FrameRounding = 7;
    style.ChildRounding = 8;
    style.ItemSpacing = {9, 8};
    style.Colors[ImGuiCol_WindowBg] = {.047f, .090f, .133f, 1};
    style.Colors[ImGuiCol_ChildBg] = {.075f, .13f, .18f, 1};
    style.Colors[ImGuiCol_Button] = {.14f, .28f, .26f, 1};
    style.Colors[ImGuiCol_ButtonHovered] = {.18f, .39f, .33f, 1};
    style.Colors[ImGuiCol_ButtonActive] = {.23f, .47f, .38f, 1};
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);
    int status = 0;
    try {
        Launcher app(window, res, data);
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

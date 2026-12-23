// SPDX-License-Identifier: GPL-3.0-or-later
//
// zen1-engine: the Zen1 Arcade engine runner.
//
// Runs one of Zen1's own machine modules (or the cabinet test card)
// fullscreen on the cabinet screen at its current mode (the resolution is
// never changed), presents the frame through the Zen1 display plan with a
// surround, plays audio, maps both panels, and talks to the frontend.

#include "controls.hpp"
#include "cps1_selftest.hpp"
#include "ipc_client.hpp"
#include "library_scan.hpp"
#include "consoles.hpp"
#include "presenter.hpp"
#include "test_card.hpp"

#include "zen1/emu/high_score_keeper.hpp"
#include "zen1/emu/score_memory.hpp"
#include "zen1/high_scores.hpp"
#include "zen1/data_root.hpp"
#include "zen1/input/gesture.hpp"

#include <fstream>
#include <iterator>
#include "zen1/display_plan.hpp"
#include "zen1/emu/games.hpp"
#include "zen1/emu/ps2.hpp"
#include "zen1/input/game_controls.hpp"
#include "zen1/input/calibration.hpp"
#include "zen1/log.hpp"
#include "zen1/settings.hpp"
#include "zen1/version.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <csignal>
#include <execinfo.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace zen1;
using namespace zen1::engine;

namespace {

volatile std::sig_atomic_t g_stop = 0;
void onSignal(int) { g_stop = 1; }

// A crash leaves its reason and a backtrace on stderr (the frontend copies
// the engine's stderr into its log), then dies with the same signal.
void onCrash(int sig) {
    const char* name = sig == SIGSEGV ? "SIGSEGV" : sig == SIGFPE ? "SIGFPE" : sig == SIGBUS ? "SIGBUS"
                     : sig == SIGILL ? "SIGILL" : sig == SIGABRT ? "SIGABRT" : "signal";
    char msg[96];
    const int n = std::snprintf(msg, sizeof msg, "zen1-engine: crashed (%s); backtrace:\n", name);
    if (n > 0) (void)!::write(2, msg, static_cast<size_t>(n));
    void* frames[48];
    const int count = ::backtrace(frames, 48);
    ::backtrace_symbols_fd(frames, count, 2);
    std::signal(sig, SIG_DFL);
    ::raise(sig);
}

enum class Mode { None, TestCard, Game, SelfTest, ListGames, Scan, RomFiles };

struct Options {
    std::string zip;
    std::string rom;       // console cartridge file (--rom)
    Mode mode = Mode::None;
    std::string game;
    std::string gamesDir;
    std::string display;   // substring of the display name, or index
    std::string scale;     // empty: saved setting
    int rotate = -1;       // extra rotation on top of the game's own; -1: saved
    std::string bezel;     // neon | black | artwork
    std::string sync;      // display | exact
    bool windowed = false;
    bool mute = false;
    std::string ipcPath;
    long long frames = 0;      // >0: exit after N frames (automated tests)
    std::string screenshot;    // with --frames: save the last frame as BMP
    std::string inputScript;   // tests: "FRAME:control[+control],..." pressed for 8 frames
    bool audioReport = false;  // tests: print the level of the sound the game made
    bool paced = false;        // tests: with --frames, still run at the game's speed
    long long stateSaveAt = -1;  // tests: save a state after this many frames
    bool stateLoad = false;      // tests: load the saved state before the first frame
    int width = 0, height = 0; // with --windowed: force a window size (tests)
};

void usage() {
    std::printf(
        "zen1-engine %s\n"
        "Usage:\n"
        "  zen1-engine --game SET [options]   play a game (ROM set from ~/Zen1Arcade/Games)\n"
        "  zen1-engine --test-card [options]  cabinet test card\n"
        "  zen1-engine --list-games           games the Zen1 engine implements (JSON)\n"
        "  zen1-engine --scan                 check the Games folder (JSON)\n"
        "Options:\n"
        "  --games-dir DIR        ROM folder (default ~/Zen1Arcade/Games)\n"
        "  --zip FILE             the zip holding --game (when its name is different)\n"
        "  --rom FILE             play a console cartridge (.nes .sfc .gb .gbc .sms .gg .pce .md, or a .zip of one)\n"
        "  --display NAME|INDEX   screen to use (default: saved, else 1280x1024, else primary)\n"
        "  --scale MODE           original | integer | pixel-perfect | stretch\n"
        "  --rotate DEG           extra rotation 0 | 90 | 180 | 270\n"
        "  --bezel KIND           neon | black | artwork\n"
        "  --sync KIND            display (smoothest) | exact (original speed)\n"
        "  --mute                 no sound\n"
        "  --windowed, --size WxH window instead of fullscreen (development)\n"
        "  --ipc PATH             frontend socket\n"
        "  --frames N             quit after N frames (tests)\n"
        "  --screenshot FILE.bmp  with --frames: save the final frame\n"
        "  --input-script SPEC    tests: presses, e.g. 120:start,300:lk+right,400-600:right (p2.lk: player 2)\n"
        "  --audio-report         tests: print how loud the game's sound was\n"
        "  --paced                tests: with --frames, run at the game's speed\n"
        "  --state-save-at N      tests: save a state (SaveStates/<set>.state) after N frames\n"
        "  --state-load           tests: load SaveStates/<set>.state before the first frame\n",
        kVersion);
}

// Test input: "120:start,300:lk+right,p2.lk,400-600:right" -> presses held
// for 8 frames, or over a frame range.
struct ScriptedPress {
    long long frame, until;
    int player;
    std::string control;
};
std::vector<ScriptedPress> parseInputScript(const std::string& spec) {
    std::vector<ScriptedPress> out;
    std::stringstream ss(spec);
    std::string item;
    while (std::getline(ss, item, ',')) {
        const auto colon = item.find(':');
        if (colon == std::string::npos) continue;
        const std::string when = item.substr(0, colon);
        const long long frame = std::atoll(when.c_str());
        const auto dash = when.find('-');
        const long long until = dash == std::string::npos ? frame + 8 : std::atoll(when.substr(dash + 1).c_str());
        std::stringstream cs(item.substr(colon + 1));
        std::string c;
        while (std::getline(cs, c, '+')) {
            int player = 0;
            if (c.rfind("p2.", 0) == 0) { player = 1; c = c.substr(3); }
            out.push_back({frame, until, player, c});
        }
    }
    return out;
}
// Scripted directions are fed in as the player's raw stick, so they go through the same
// joystick filter as a real panel, Steam Deck or keyboard.
void applyScriptDirections(const std::vector<ScriptedPress>& script, long long frame, std::array<LogicalPanel, 2>& lp) {
    for (const auto& p : script) {
        if (frame < p.frame || frame >= p.until) continue;
        auto& l = lp[static_cast<size_t>(p.player)];
        if (p.control == "up") l.dirY = -1;
        else if (p.control == "down") l.dirY = 1;
        else if (p.control == "left") l.dirX = -1;
        else if (p.control == "right") l.dirX = 1;
    }
}
void applyInputScript(const std::vector<ScriptedPress>& script, long long frame, emu::CabinetInput& in) {
    static const char* names[6] = {"lp", "mp", "hp", "lk", "mk", "hk"};
    for (const auto& p : script) {
        if (frame < p.frame || frame >= p.until) continue;
        auto& o = in.player[static_cast<size_t>(p.player)];
        if (p.control == "start") o.start = true;
        else if (p.control == "coin") o.coin = true;
        for (size_t b = 0; b < 6; ++b)
            if (p.control == names[b]) o.button[b] = true;
    }
}

bool parseArgs(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : std::string(); };
        if (a == "--test-card") o.mode = Mode::TestCard;
        else if (a == "--game") { o.mode = Mode::Game; o.game = next(); }
        else if (a == "--cps1-selftest") o.mode = Mode::SelfTest;
        else if (a == "--list-games") o.mode = Mode::ListGames;
        else if (a == "--rom-files") { o.mode = Mode::RomFiles; o.game = next(); }
        else if (a == "--scan") o.mode = Mode::Scan;
        else if (a == "--games-dir") o.gamesDir = next();
        else if (a == "--zip") o.zip = next();
        else if (a == "--rom") { o.mode = Mode::Game; o.rom = next(); }
        else if (a == "--display") o.display = next();
        else if (a == "--scale") { o.scale = next(); if (!scaleModeFromString(o.scale)) return false; }
        else if (a == "--rotate") { o.rotate = std::atoi(next().c_str()); if (!rotationFromDegrees(o.rotate)) return false; }
        else if (a == "--bezel") o.bezel = next();
        else if (a == "--sync") o.sync = next();
        else if (a == "--mute") o.mute = true;
        else if (a == "--windowed") o.windowed = true;
        else if (a == "--ipc") o.ipcPath = next();
        else if (a == "--frames") o.frames = std::atoll(next().c_str());
        else if (a == "--screenshot") o.screenshot = next();
        else if (a == "--input-script") o.inputScript = next();
        else if (a == "--audio-report") o.audioReport = true;
        else if (a == "--paced") o.paced = true;
        else if (a == "--state-save-at" && i + 1 < argc) o.stateSaveAt = std::atoll(argv[++i]);
        else if (a == "--state-load") o.stateLoad = true;
        else if (a == "--size") {
            const std::string s = next();
            if (std::sscanf(s.c_str(), "%dx%d", &o.width, &o.height) != 2) return false;
        } else if (a == "--help" || a == "-h") return false;
        else return false;
    }
    return o.mode != Mode::None && (o.mode != Mode::Game || !o.game.empty() || !o.rom.empty());
}

SDL_DisplayID chooseDisplay(const std::string& wanted) {
    int count = 0;
    SDL_DisplayID* ids = SDL_GetDisplays(&count);
    SDL_DisplayID chosen = 0;
    if (ids) {
        for (int i = 0; i < count && !chosen && !wanted.empty(); ++i) {
            const char* name = SDL_GetDisplayName(ids[i]);
            if (wanted == std::to_string(i) || (name && std::string(name).find(wanted) != std::string::npos))
                chosen = ids[i];
        }
        // An external 1280x1024 cabinet screen wins over the Deck's own panel.
        for (int i = 0; i < count && !chosen; ++i) {
            const SDL_DisplayMode* m = SDL_GetDesktopDisplayMode(ids[i]);
            if (m && m->w == 1280 && m->h == 1024) chosen = ids[i];
        }
        SDL_free(ids);
    }
    return chosen ? chosen : SDL_GetPrimaryDisplay();
}

std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// Audio out with gentle rate control: the queue is kept near its target by
// nudging the playback rate (at most 1.5%), so video can follow the
// display's refresh without audio drifting or crackling.
class AudioOut {
public:
    bool open(int rate) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            log::warn(std::string("audio unavailable: ") + SDL_GetError());
            return false;
        }
        const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, rate};
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!stream_) {
            log::warn(std::string("audio device: ") + SDL_GetError());
            return false;
        }
        bytesPerSec_ = rate * 4;
        SDL_SetAudioStreamGain(stream_, gain_);
        SDL_ResumeAudioStreamDevice(stream_);
        log::info("audio: " + std::to_string(rate) + " Hz stereo");
        return true;
    }
    void push(const std::vector<std::int16_t>& s) {
        if (!stream_ || s.empty()) return;
        const int target = bytesPerSec_ * 60 / 1000;  // 60 ms
        int queued = SDL_GetAudioStreamQueued(stream_);
        ++pushes_;
        // Start with the whole cushion: built up only by the rate correction, it took seconds, and until
        // then any small delay was a gap. And when the device ran dry (SDL keeps a few samples back for its
        // resampler, so "dry" is never exactly 0) put it back at once: going on with an empty queue makes a
        // tiny gap at every small delay after it, which is heard as crackling. One short pause instead.
        const bool dry = queued < bytesPerSec_ * 3 / 1000;
        if (dry) {
            if (pushes_ > 1) ++underruns_;
            silence_.assign(static_cast<size_t>(target) * 3 / 4 / sizeof(std::int16_t) & ~size_t{1}, 0);
            SDL_PutAudioStreamData(stream_, silence_.data(), static_cast<int>(silence_.size() * sizeof(std::int16_t)));
            queued += static_cast<int>(silence_.size() * sizeof(std::int16_t));
        }
        if (queued > target * 5) {  // after a stall: drop the backlog instead of lagging
            SDL_ClearAudioStream(stream_);
            queued = 0;
            ++drops_;
        }
        // Play slightly faster or slower so the queue stays at its target. The game's clock and the sound
        // card's always differ a little (or a lot: a 59.19 Hz game shown at 60 Hz), so the correction that
        // is needed all the time is learned (drift_). Without that the queue came to rest wherever the
        // error happened to be large enough: at a third of the target, or at twice of it.
        level_ = dry ? target * 0.75 : level_ + 0.08 * (queued - level_);
        const double err = std::clamp((level_ - target) / target, -1.0, 1.0);
        drift_ = std::clamp(drift_ + err * 6e-5, -0.015, 0.015);
        ratio_ = std::clamp(1.0 + drift_ + err * 0.03, 0.98, 1.02);
        if (pushes_ > 120) {
            ratioMin_ = std::min(ratioMin_, ratio_);
            ratioMax_ = std::max(ratioMax_, ratio_);
        }
        SDL_SetAudioStreamFrequencyRatio(stream_, static_cast<float>(ratio_));
        SDL_PutAudioStreamData(stream_, s.data(), static_cast<int>(s.size() * sizeof(std::int16_t)));
    }
    ~AudioOut() {
        if (stream_) SDL_DestroyAudioStream(stream_);
    }
    void setGain(float g) {
        gain_ = g;
        if (stream_) SDL_SetAudioStreamGain(stream_, g);
    }
    void clear() {
        if (stream_) SDL_ClearAudioStream(stream_);
    }
    // Tests: how steady playback was (the rate correction should stay within
    // a fraction of a percent; drops and underruns are audible).
    std::string report() const {
        char b[200];
        std::snprintf(b, sizeof b, "audio playback: %ld pushes, %ld underruns, %ld backlog drops, rate correction %.4f..%.4f",
                      pushes_, underruns_, drops_, pushes_ > 120 ? ratioMin_ : 1.0, pushes_ > 120 ? ratioMax_ : 1.0);
        return b;
    }
    bool isOpen() const { return stream_ != nullptr; }

private:
    long pushes_ = 0, underruns_ = 0, drops_ = 0;
    std::vector<std::int16_t> silence_;
    double ratioMin_ = 10, ratioMax_ = 0;
    SDL_AudioStream* stream_ = nullptr;
    int bytesPerSec_ = 0;
    double ratio_ = 1.0;
    double level_ = 0, drift_ = 0;
    float gain_ = 1.0f;
};

// Per-game settings in Configurations/games/<set>.toml override the
// defaults in display.toml; command-line options override both.
struct GameDisplay {
    ScaleMode scale = ScaleMode::Original;
    int rotate = 0;
    std::string bezel = "black";
    std::string sync = "display";
    std::optional<Rect> crop;  // learned picture area (Smart)
    std::string anchor = "auto";
    bool cropLocked = false;   // set by the user: not changed automatically
};

// Save states: one per game, ~/Zen1Arcade/SaveStates/<set>.state.
bool saveStateFile(const DataPaths& paths, const std::string& set, emu::Machine& m) {
    const auto d = m.saveState();
    if (d.empty()) return false;
    std::error_code ec;
    std::filesystem::create_directories(paths.saveStates(), ec);
    const auto file = paths.saveStates() / (set + ".state");
    const auto tmp = file.string() + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
        if (!f) return false;
    }
    std::filesystem::rename(tmp, file, ec);
    return !ec;
}
bool loadStateFile(const DataPaths& paths, const std::string& set, emu::Machine& m) {
    std::ifstream f(paths.saveStates() / (set + ".state"), std::ios::binary);
    if (!f) return false;
    std::vector<std::uint8_t> d((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return m.loadState(d);
}

// Battery-backed memory. An arcade board's (where Neo Geo keeps its high
// scores) is Saves/HighScores/<set>.nv; a console cartridge's save game is
// Saves/<set>.nv, which no high score reset touches.
std::filesystem::path nvramFile(const DataPaths& paths, const std::string& set) {
    return consoles::registeredRom(set) ? paths.saves() / (set + ".nv") : scores::memoryFile(paths.saves(), set);
}
void loadNvram(const DataPaths& paths, const std::string& set, emu::Machine& m) {
    if (!consoles::registeredRom(set)) return emu::loadScoreMemory(paths.saves(), set, m);
    const auto d = scores::readFile(nvramFile(paths, set));
    if (!d.empty()) m.setNvram(d);
}
void saveNvram(const DataPaths& paths, const std::string& set, emu::Machine& m) {
    scores::finishBackground();
    m.persist();
    scores::finishBackground();
    const auto d = m.nvram();
    if (!d.empty()) scores::writeFileSafely(nvramFile(paths, set), d);
}

// Arcade battery memory is also saved while the game runs, so a crash or a
// power cut loses at most a few seconds of it.
struct NvramWatch {
    std::vector<std::uint8_t> last;
    int frames = 0;
    void frame(const DataPaths& paths, const std::string& set, emu::Machine& m) {
        if (++frames < 600) return;  // about every 10 s
        frames = 0;
        m.persist();
        auto d = m.nvram();
        if (d.empty() || d == last) return;
        if (scores::inBackground([file = nvramFile(paths, set), d] { scores::writeFileSafely(file, d); })) last = std::move(d);
    }
};

// Machines without battery memory: the score table in RAM. Console cartridges by their contents.
std::unique_ptr<emu::HighScoreKeeper> scoreKeeper(const DataPaths& paths, const std::string& set) {
    const auto rom = consoles::registeredRom(set);
    const std::string key = rom ? consoles::scoreKey(*rom) : set;
    if (key.empty()) return nullptr;
    auto def = rom ? engine::cartridgeScores(*rom, paths.scoreDefinitions()) : emu::scoreDefinition(key, paths.scoreDefinitions());
    if (def.empty()) {
        if (rom) log::info("high scores: none known for " + key);
        return nullptr;
    }
    if (rom) log::info("high scores: " + key + (def.exact ? " (exact)" : ""));
    return std::make_unique<emu::HighScoreKeeper>(scores::tableFile(paths.saves(), key), std::move(def));
}

GameDisplay resolveDisplay(const DataPaths& paths, const std::string& set, const Options& o) {
    Settings global, game;
    global.load(paths.displayFile());
    if (!set.empty()) game.load(paths.configs() / "games" / (set + ".toml"));
    auto pick = [&](const std::string& key, const std::string& cli, const std::string& def) {
        if (!cli.empty()) return cli;
        if (game.has("display." + key)) return game.getString("display." + key);
        return global.getString("game." + key, def);
    };
    GameDisplay d;
    d.scale = scaleModeFromString(pick("scale", o.scale, "smart")).value_or(ScaleMode::Smart);
    d.crop = rectFromString(game.getString("display.crop"));
    d.anchor = pick("anchor", "", "auto");
    d.cropLocked = game.getBool("display.crop_locked", false);
    d.bezel = pick("bezel", o.bezel, "black");  // the game, full screen, nothing round it
    d.sync = pick("sync", o.sync, "display");
    d.rotate = o.rotate >= 0 ? o.rotate : static_cast<int>(game.getInt("display.rotate", 0));
    return d;
}

}  // namespace

// The game's own profile: cabinet buttons to the game's buttons (both players), and its keyboard keys
// (they press Player 1's game buttons and directions).
void applyGameControls(const input::GameControls& gc, emu::CabinetInput& in) {
    if (gc.isDefault()) return;
    for (auto& pl : in.player) pl.button = gc.apply(pl.button);
    if (gc.keys.empty()) return;
    const bool* k = SDL_GetKeyboardState(nullptr);
    if (!k) return;
    auto& p = in.player[0];
    for (const auto& [action, name] : gc.keys) {
        const SDL_Scancode sc = SDL_GetScancodeFromName(name.c_str());
        if (sc == SDL_SCANCODE_UNKNOWN || !k[sc]) continue;
        if (action == "up") p.up = true;
        else if (action == "down") p.down = true;
        else if (action == "left") p.left = true;
        else if (action == "right") p.right = true;
        else if (action.size() == 2 && action[0] == 'b') p.button[static_cast<size_t>(action[1] - '1')] = true;
    }
}

int main(int argc, char** argv) {
    Options opt;
    if (!parseArgs(argc, argv, opt)) {
        usage();
        return 2;
    }
    const DataPaths paths{defaultDataRoot()};
    const fs::path gamesDir = opt.gamesDir.empty() ? paths.games() : fs::path(opt.gamesDir);
    if (!opt.zip.empty() && !opt.game.empty()) emu::setZipOverride(opt.game, opt.zip);
    consoles::setDataDirs(paths.saves(), paths.bios());
    if (!opt.rom.empty()) {
        const consoles::System* sys = nullptr;
        if (const auto* s = consoles::systemForFile(opt.rom)) sys = s;
        else sys = consoles::systemInZip(opt.rom);
        if (!sys) {
            std::fprintf(stderr, "zen1-engine: %s is not a console cartridge Zen1 knows\n", opt.rom.c_str());
            return 2;
        }
        if (opt.game.empty()) opt.game = consoles::setIdFor(*sys, opt.rom);
        consoles::registerRom(opt.game, opt.rom);
        if (sys->id == "ps2") {
            // The disc's default layout, then Configurations/games/<set>.toml [ps2] for each player.
            const auto disc = emu::ps2::readDisc(opt.rom);
            Settings game;
            game.load(paths.configs() / "games" / (opt.game + ".toml"));
            std::array<emu::ps2::Profile, 2> pads;
            std::vector<std::string> problems;
            for (int pl = 0; pl < 2; ++pl) {
                pads[static_cast<size_t>(pl)] = emu::ps2::defaultProfileFor(disc ? disc->serial : "");
                emu::ps2::applySettings(pads[static_cast<size_t>(pl)], game, pl, &problems);
            }
            for (const auto& pr : problems) log::warn("ps2 controls: " + pr + " (ignored)");
            for (int pl = 0; pl < 2; ++pl) {
                const auto& p = pads[static_cast<size_t>(pl)];
                std::string line = "ps2 controls P" + std::to_string(pl + 1) + ":";
                for (int b = 0; b < 6; ++b)
                    line += std::string(" ") + std::to_string(b + 1) + "=" + emu::ps2::padLabel(p.button[static_cast<size_t>(b)]);
                line += ", combos " + (p.combos.empty() ? std::string("none") : emu::ps2::combosToString(p.combos)) +
                        " (window " + std::to_string(p.comboWindow) + " frames), stick = D-pad + left stick";
                log::info(line);
            }
            consoles::setPs2Pads(pads);
        }
    }

    if (opt.mode == Mode::RomFiles) {
        // The files a set needs: name, CRC-32, bytes (tests and diagnostics).
        std::map<std::string, std::pair<std::uint32_t, std::uint32_t>> files;
        for (const auto& f : emu::romFilesFor(opt.game))
            if (f.name) {
                auto& e = files[f.name];
                e.first = f.crc;
                e.second += f.length;
            }
        for (const auto& [n, e] : files) std::printf("%s %08x %u\n", n.c_str(), e.first, e.second);
        return files.empty() ? 2 : 0;
    }
    if (opt.mode == Mode::ListGames) {
        std::fputs(listGamesJson().c_str(), stdout);
        return 0;
    }
    if (opt.mode == Mode::Scan) {
        std::fputs(scanJson(gamesDir).c_str(), stdout);
        return 0;
    }

    for (int sig : {SIGSEGV, SIGFPE, SIGBUS, SIGILL, SIGABRT}) std::signal(sig, onCrash);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
    const auto ensured = ensureDataRoot(paths.root);
    if (ensured.ok) log::openSessionLog(paths.logs(), "engine");
    log::info(std::string("zen1-engine ") + kVersion + " starting");

    IpcClient ipc;
    if (!opt.ipcPath.empty() && !ipc.connect(opt.ipcPath))
        log::warn("could not connect to frontend at " + opt.ipcPath);

    // Load the game before opening a window, so a missing ROM never flashes
    // a black screen: the frontend shows the explanation instead.
    std::unique_ptr<emu::Machine> machine;
    std::string setName;
    std::unique_ptr<emu::HighScoreKeeper> keeper;
    NvramWatch nvramWatch;
    input::GameControls gameControls;
    if (opt.mode == Mode::Game) {
        std::string err;
        machine = emu::createMachine(opt.game, gamesDir, &err);
        if (!machine) {
            log::error("cannot start " + opt.game + ": " + err);
            std::fprintf(stderr, "zen1-engine: %s\n", err.c_str());
            std::string oneLine = err;
            std::replace(oneLine.begin(), oneLine.end(), '\n', ' ');
            ipc.send("error " + oneLine);
            return 3;
        }
        setName = opt.game;
        loadNvram(paths, setName, *machine);
        keeper = scoreKeeper(paths, setName);
        log::info("game: " + opt.game);
        // This game's own control profile (SETUP > Controls for this game), found by its content.
        std::string key = opt.rom.empty() ? std::string() : consoles::profileKey(opt.rom);
        if (key.empty()) key = opt.game;
        gameControls = input::loadGameControls(input::gameControlsFile(paths.configs(), key));
        if (!gameControls.isDefault()) {
            std::string line = "controls: profile " + key + ":";
            for (int c = 0; c < 6; ++c)
                line += " " + std::to_string(c + 1) + "->" + (gameControls.assign[static_cast<size_t>(c)] < 0 ? std::string("-")
                                                              : std::to_string(gameControls.assign[static_cast<size_t>(c)] + 1));
            for (const auto& [a, k] : gameControls.keys) line += " " + a + "=" + k;
            log::info(line);
        } else {
            log::info("controls: game defaults (" + key + ")");
        }
    } else if (opt.mode == Mode::SelfTest) {
        machine = makeCps1SelfTest();
        setName = "cps1-selftest";
    }
    const GameDisplay gd = resolveDisplay(paths, machine ? setName : std::string(), opt);

    Settings displaySettings;
    displaySettings.load(paths.displayFile());
    if (opt.display.empty()) opt.display = displaySettings.getString("cabinet.sdl_display");

    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD)) {
        log::error(std::string("SDL_Init failed: ") + SDL_GetError());
        ipc.send("error sdl-init");
        return 1;
    }

    const SDL_DisplayID displayId = chooseDisplay(opt.display);
    const SDL_DisplayMode* desk = SDL_GetDesktopDisplayMode(displayId);
    const int deskW = desk ? desk->w : 1280, deskH = desk ? desk->h : 1024;
    const double displayHz = desk && desk->refresh_rate > 1.0f ? desk->refresh_rate : 60.0;
    const char* dname = SDL_GetDisplayName(displayId);
    log::info("display: " + std::string(dname ? dname : "?") + " " + std::to_string(deskW) + "x" +
              std::to_string(deskH) + " @" + std::to_string(displayHz));

    SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Zen1 Arcade");
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(displayId));
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(displayId));
    const int winW = opt.windowed ? (opt.width > 0 ? opt.width : deskW / 2) : deskW;
    const int winH = opt.windowed ? (opt.height > 0 ? opt.height : deskH / 2) : deskH;
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, winW);
    SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, winH);
    // Borderless "desktop" fullscreen: uses the screen's current mode, never switches it.
    SDL_SetBooleanProperty(props, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, !opt.windowed);
    SDL_Window* window = SDL_CreateWindowWithProperties(props);
    SDL_DestroyProperties(props);
    if (!window) {
        log::error(std::string("window: ") + SDL_GetError());
        ipc.send("error window");
        SDL_Quit();
        return 1;
    }
    SDL_HideCursor();

    SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
    if (!renderer) {
        log::error(std::string("renderer: ") + SDL_GetError());
        ipc.send("error renderer");
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    const bool unpaced = opt.frames > 0 && !opt.paced;
    SDL_SetRenderVSync(renderer, unpaced ? 0 : 1);  // tests run as fast as they can, unless --paced

    // Source frame: the machine's native picture, or the test card.
    const emu::VideoInfo vi = machine ? machine->video()
                                      : emu::VideoInfo{kCardWidth, kCardHeight, kCardAspect, 0, 60.0};
    SDL_Texture* tex = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING,
                                         vi.width, vi.height);
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    std::vector<std::uint32_t> cardPixels;
    if (!machine) cardPixels.resize(static_cast<size_t>(kCardWidth * kCardHeight));
    Frame cardFrame{cardPixels.data(), kCardWidth, kCardHeight};

    const Rotation rotation =
        rotationFromDegrees(((vi.rotation + gd.rotate) % 360 + 360) % 360).value_or(Rotation::R0);
    auto presenter = std::make_unique<Presenter>(renderer, paths.artwork(), setName, gd.bezel);

    // Cabinet master volume: 0 / 50 / 100 %, shared with the frontend.
    int volume = 100;
    {
        Settings st;
        st.load(paths.settingsFile());
        volume = input::volumePreset(static_cast<int>(st.getInt("audio.volume", 100)));
    }
    auto audio = std::make_unique<AudioOut>();
    audio->setGain(input::volumeGain(volume));
    if (machine && !opt.mute) audio->open(machine->audioSampleRate());
    std::vector<std::int16_t> samples;

    auto controlsPtr = std::make_unique<Controls>();
    Controls& controls = *controlsPtr;
    controls.refresh(paths.controlsFile());
    ipc.send("ready");

    // Frame pacing: when the display refresh is close to the game's (CPS1
    // is 59.64 Hz on a 60 Hz screen) run one game frame per refresh for
    // perfectly smooth motion; otherwise follow the original speed by clock.
    // The pacing below is recomputed if the machine later reports a more
    // exact frame rate, or if the display turns out not to wait for its
    // refresh (then "one frame per refresh" would run the game too fast).
    double gameHz = vi.refreshHz > 1.0 ? vi.refreshHz : 60.0;
    bool vsyncPaces = true;  // presenting a frame really waits for the display
    bool lockToDisplay = false;
    Uint64 gamePeriodNs = 0, minLoopNs = 0;
    long slowFrames = 0;
    Uint64 longestFrameNs = 0;
    auto setPacing = [&] {
        lockToDisplay = unpaced || (vsyncPaces && gd.sync != "exact" && std::abs(displayHz - gameHz) / gameHz < 0.015);
        gamePeriodNs = static_cast<Uint64>(1e9 / gameHz);
        // With one frame per refresh, vsync sets the pace and this is only a
        // safety floor; by the clock, frames are spaced by the game's period.
        minLoopNs = static_cast<Uint64>(1e9 / (lockToDisplay ? displayHz : gameHz) * (lockToDisplay ? 0.97 : 0.5));
        log::info(std::string("sync: ") + (lockToDisplay ? "one frame per display refresh" : "original speed") +
                  " (game " + std::to_string(gameHz) + " Hz, display " + std::to_string(displayHz) + " Hz)");
    };
    setPacing();
    Uint64 pacingCheckNs = 0;
    int pacingChecks = 0;  // the first check comes sooner: a display that does not pace is caught early
    long long pacingCheckFrames = 0;

    // Smart picture: learn which part of the frame the game really uses.
    ContentTracker tracker(vi.width, vi.height);
    std::optional<Rect> crop = gd.scale == ScaleMode::Smart ? gd.crop : std::nullopt;
    if (crop) tracker.seed(*crop);
    unsigned long long gameFrames = 0;
    const auto script = parseInputScript(opt.inputScript);
    long long machineFrames = 0;
    double audioSumSq = 0;
    double audioSideSq[2] = {0, 0};  // left, right
    long long audioCountAt120 = 0;
    Uint64 frame120Ns = 0;
    long long audioCount = 0;
    int audioPeak = 0;
    auto saveCrop = [&](const Rect& r) {
        const auto file = paths.configs() / "games" / (setName + ".toml");
        std::error_code ec;
        std::filesystem::create_directories(file.parent_path(), ec);
        Settings st;
        st.load(file);
        st.set("display.crop", rectToString(r));
        st.save(file);
        log::info("display: picture area of " + setName + " is " + rectToString(r));
    };

    CardInfo info;
    CoinStart coinStart[2];
    input::ButtonGesture gesture[2];
    HoldButton exitButton[2], restartButton[2];
    std::array<bool, 2> prevVolDown{}, prevVolUp{};
    Uint64 volumeShownUntil = 0;
    Uint64 stateShownUntil = 0;
    std::string stateMessage;
    // Joystick directions: Automatic / Four-way / Eight-way per player, then the game's own override.
    std::array<input::DirectionFilter, 2> dirFilter;
    {
        const auto* gi = machine ? emu::findGame(setName) : nullptr;
        const auto cls = input::classifyStick(setName, gi ? gi->joystick : "8-way");
        auto js = input::loadJoystickSettings(paths.controlsFile());
        js = input::loadGameJoystickSettings(paths.configs() / "games" / (setName + ".toml"), js);
        for (size_t p = 0; p < 2; ++p) {
            dirFilter[p].setWays(input::effectiveWays(js.mode[p], cls));
            dirFilter[p].setTapHoldFrames(js.tapHold);
        }
        log::info("joystick: P1 " + std::string(input::joystickModeKey(js.mode[0])) + " -> " +
                  std::to_string(dirFilter[0].ways()) + "-way, P2 " + input::joystickModeKey(js.mode[1]) + " -> " +
                  std::to_string(dirFilter[1].ways()) + "-way (" + (cls.verified ? "verified" : "unverified") +
                  " classification)");
    }
    Uint64 last = SDL_GetTicksNS(), loopStart = last, accumulator = 0;
    const Uint64 startedNs = last;
    double avgFrameNs = 1e9 / 60.0;
    std::string exitReason = "quit";
    bool running = true;
    unsigned long long presented = 0;

    const bool launchedByFrontend = !opt.ipcPath.empty();
    bool firstInputLogged[2] = {false, false};
    Uint64 escDownNs = 0;
    while (running && !g_stop) {
        if (escDownNs && SDL_GetTicksNS() - escDownNs > 2'000'000'000ULL) {
            exitReason = "keyboard-hold";
            running = false;
        }
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_EVENT_QUIT) running = false;
            else if (ev.type == SDL_EVENT_KEY_DOWN && ev.key.key == SDLK_ESCAPE && !ev.key.repeat) {
                // Started from the library, Escape is often a game button in
                // disguise (the Steam Deck's desktop controls send it for B):
                // it must be held for 2 s. Run by hand, it leaves at once.
                if (launchedByFrontend) escDownNs = SDL_GetTicksNS();
                else {
                    exitReason = "keyboard";
                    running = false;
                }
            } else if (ev.type == SDL_EVENT_KEY_UP && ev.key.key == SDLK_ESCAPE) {
                escDownNs = 0;
            } else if (ev.type == SDL_EVENT_KEY_DOWN && !ev.key.repeat && machine &&
                       (ev.key.key == SDLK_F5 || ev.key.key == SDLK_F9)) {
                // F5 saves the game's state, F9 returns to it.
                const bool save = ev.key.key == SDLK_F5;
                const bool ok = save ? saveStateFile(paths, setName, *machine) : loadStateFile(paths, setName, *machine);
                stateMessage = save ? (ok ? "STATE SAVED" : "SAVE STATES ARE NOT AVAILABLE FOR THIS GAME")
                                    : (ok ? "STATE LOADED" : "NO SAVED STATE");
                stateShownUntil = SDL_GetTicksNS() + 2'000'000'000ULL;
                log::info(std::string("state: ") + (save ? "save " : "load ") + (ok ? "ok" : "failed"));
            } else {
                controls.handleEvent(ev);
            }
        }
        while (auto msg = ipc.poll()) {
            if (*msg == "exit") {
                exitReason = "frontend";
                running = false;
            } else if (*msg == "ping") {
                ipc.send("pong");
            }
        }

        const Uint64 now = SDL_GetTicksNS();
        controls.update();
        // Dedicated player buttons (see zen1/input/gesture.hpp):
        //   single press = coin + start
        //   double press = volume (1P down, 2P up)
        //   hold 5 s     = 1P back to the library, 2P restart the game
        const double nowS = static_cast<double>(now) / 1e9;
        const auto& lp = controls.logical();
        // The first thing each player does is logged (where input comes
        // from is the first question when controls seem dead or odd).
        for (int p = 0; p < 2; ++p) {
            if (firstInputLogged[p]) continue;
            bool any = lp[p].dirX || lp[p].dirY || lp[p].player;
            for (bool b : lp[p].action) any = any || b;
            if (any) {
                firstInputLogged[p] = true;
                log::info("input: first press from P" + std::to_string(p + 1) + " (" + lp[p].source + ")");
            }
        }
        const auto g1 = gesture[0].update(lp[0].player, nowS);
        const auto g2 = gesture[1].update(lp[1].player, nowS);
        using GE = input::ButtonGesture::Event;
        int volumeChange = 0;  // -1 down, +1 up
        bool wantExit = false, wantRestart = false;
        if (g1.event == GE::Single) coinStart[0].trigger();
        if (g2.event == GE::Single) coinStart[1].trigger();
        if (g1.event == GE::Double) volumeChange = -1;
        if (g2.event == GE::Double) volumeChange = 1;
        if (g1.event == GE::Long) wantExit = true;
        if (g2.event == GE::Long) wantRestart = true;
        // Separately mapped system buttons, if the user set any.
        for (size_t p = 0; p < 2; ++p) {
            if (lp[p].volumeDown && !prevVolDown[p]) volumeChange = -1;
            if (lp[p].volumeUp && !prevVolUp[p]) volumeChange = 1;
            prevVolDown[p] = lp[p].volumeDown;
            prevVolUp[p] = lp[p].volumeUp;
            if (exitButton[p].update(lp[p].exitGame, nowS)) wantExit = true;
            if (restartButton[p].update(lp[p].restartGame, nowS)) wantRestart = true;
        }
        if (volumeChange) {
            const int v = volumeChange < 0 ? input::volumeDown(volume) : input::volumeUp(volume);
            log::info("volume " + std::to_string(volume) + " -> " + std::to_string(v));
            volume = v;
            audio->setGain(input::volumeGain(volume));
            Settings st;
            st.load(paths.settingsFile());
            st.set("audio.volume", static_cast<long long>(volume));
            st.save(paths.settingsFile());
            ipc.send("volume " + std::to_string(volume));
            volumeShownUntil = now + 2'000'000'000ULL;
        }
        if (wantExit) {
            exitReason = "player1-hold";
            running = false;
        }
        if (wantRestart && machine && running) {
            log::info("restart: player 2 hold");
            std::string err;
            if (opt.mode == Mode::Game) {
                if (keeper) keeper->flush(*machine);
                saveNvram(paths, setName, *machine);
            }
            auto fresh = opt.mode == Mode::SelfTest ? makeCps1SelfTest() : emu::createMachine(setName, gamesDir, &err);
            if (fresh) {
                if (opt.mode == Mode::Game) {
                    loadNvram(paths, setName, *fresh);
                    keeper = scoreKeeper(paths, setName);
                }
                machine = std::move(fresh);  // the old machine and all its memory are released here
                audio->clear();
                for (auto& f : dirFilter) f.reset();
                for (auto& c : coinStart) c = CoinStart{};
                accumulator = 0;
            } else {
                log::warn("restart failed: " + err);
            }
            ipc.send("restarted");
        }
        const double exitProgress = g1.progress;
        struct { double progress; } hold1{g1.progress}, hold2{g2.progress};

        int outW = 0, outH = 0;
        SDL_GetRenderOutputSize(renderer, &outW, &outH);
        PlanRequest req;
        req.video = {vi.width, vi.height, vi.aspect};
        req.screenWidth = outW;
        req.screenHeight = outH;
        req.mode = gd.scale;
        req.rotation = rotation;
        req.crop = crop;
        // Placement. Auto: centred, except with a scenery background the
        // picture goes to the bottom (wide games) so the scenery shows above.
        if (auto a = anchorFromString(gd.anchor)) req.anchor = *a;
        else if (gd.bezel == "scenery") req.anchor = Anchor::Bottom;
        const auto plan = computeDisplayPlan(req);

        avgFrameNs = avgFrameNs * 0.95 + static_cast<double>(now - last) * 0.05;
        last = now;
        // The machine's rate can change while it runs (a PAL PlayStation 2 game switched to its 60 Hz
        // mode, or a more exact measurement). At the old rate the game would run slow and its sound
        // would fall short all the time, so follow it at once.
        if (machine) {
            const double hz = machine->video().refreshHz;
            if (hz > 1.0 && std::abs(hz - gameHz) / gameHz > 0.0005) {
                log::info("sync: the machine runs at " + std::to_string(hz) + " Hz");
                gameHz = hz;
                setPacing();
                accumulator = 0;
            }
        }
        // Every 2 s: does the display really pace one frame per refresh?
        if (!pacingCheckNs) {
            pacingCheckNs = now;
            pacingCheckFrames = static_cast<long long>(presented);
        } else if (now - pacingCheckNs > (pacingChecks ? 2'000'000'000ULL : 750'000'000ULL) ||
                   (unpaced && presented % 120 == 0)) {
            ++pacingChecks;
            const double loopHz = static_cast<double>(static_cast<long long>(presented) - pacingCheckFrames) * 1e9 /
                                  static_cast<double>(now - pacingCheckNs);
            bool change = false;
            if (!unpaced && lockToDisplay && loopHz > displayHz * 1.01) {
                log::warn("sync: the display does not wait for its refresh (" + std::to_string(loopHz) +
                          " frames/s on a " + std::to_string(displayHz) + " Hz display): pacing by the clock");
                vsyncPaces = false;
                change = true;
            }
            if (change) {
                setPacing();
                accumulator = 0;
            }
            pacingCheckNs = now;
            pacingCheckFrames = static_cast<long long>(presented);
        }

        if (machine) {
            int toRun = 1;
            if (!lockToDisplay) {
                accumulator += std::min<Uint64>(now - loopStart, gamePeriodNs * 4);
                toRun = 0;
                while (accumulator >= gamePeriodNs && toRun < 2) {
                    accumulator -= gamePeriodNs;
                    ++toRun;
                }
                if (accumulator > gamePeriodNs * 2) accumulator = 0;  // too slow: don't spiral
            }
            loopStart = now;
            for (int f = 0; f < toRun; ++f) {
                auto panels = controls.logical();
                applyScriptDirections(script, machineFrames, panels);
                emu::CabinetInput in = toCabinetInput(panels, dirFilter);
                for (size_t p = 0; p < 2; ++p) {
                    coinStart[p].step(in.player[p].coin, in.player[p].start);
                    in.player[p].coin = in.player[p].coin || controls.logical()[p].coin;    // own COIN button
                    in.player[p].start = in.player[p].start || controls.logical()[p].start; // own START button
                }
                if (machineFrames == 0 && opt.stateLoad) {
                    const bool loaded = loadStateFile(paths, setName, *machine);
                    if (loaded && keeper) keeper->stateLoaded();
                    log::info(std::string("state: load ") + (loaded ? "ok" : "failed"));
                }
                applyInputScript(script, machineFrames++, in);
                applyGameControls(gameControls, in);
                machine->setInput(in);
                const Uint64 frameStart = SDL_GetTicksNS();
                machine->runFrame();
                if (keeper)
                    keeper->frame(*machine, std::any_of(in.player.begin(), in.player.end(),
                                                        [](const emu::PlayerInput& p) { return p.coin || p.start; }));
                if (opt.mode == Mode::Game && !consoles::registeredRom(setName)) nvramWatch.frame(paths, setName, *machine);
                {  // how long the emulation itself took: frames slower than the game's own rate stutter
                    const Uint64 took = SDL_GetTicksNS() - frameStart;
                    if (gamePeriodNs && took > gamePeriodNs) ++slowFrames;
                    longestFrameNs = std::max(longestFrameNs, took);
                }
                if (opt.stateSaveAt >= 0 && machineFrames == opt.stateSaveAt)
                    log::info(std::string("state: save ") + (saveStateFile(paths, setName, *machine) ? "ok" : "failed"));
                machine->takeAudio(samples);
                if (machineFrames == 121) {
                    audioCountAt120 = audioCount;
                    frame120Ns = SDL_GetTicksNS();
                }
                if (opt.audioReport)
                    for (size_t i = 0; i < samples.size(); ++i) {
                        const auto v = samples[i];
                        audioSumSq += static_cast<double>(v) * v;
                        audioSideSq[i & 1] += static_cast<double>(v) * v;
                        audioPeak = std::max(audioPeak, std::abs(static_cast<int>(v)));
                        ++audioCount;
                    }
                audio->push(samples);
                samples.clear();
            }
            SDL_UpdateTexture(tex, nullptr, machine->frame(), vi.width * 4);
            if (gd.scale == ScaleMode::Smart && !gd.cropLocked && opt.mode == Mode::Game) {
                tracker.feed(machine->frame(), gameFrames++);
                const bool grew = tracker.grew();
                if (auto c = tracker.crop(); c && (!crop || (grew && !(*c == *crop)))) {
                    crop = c;
                    saveCrop(*c);
                } else if (!c && crop && grew) {
                    crop.reset();  // the game uses (nearly) the whole frame after all
                    const auto file = paths.configs() / "games" / (setName + ".toml");
                    Settings st;
                    st.load(file);
                    st.remove("display.crop");
                    st.save(file);
                }
            }
        } else {
            info.panels = controls.raw();
            info.measuredHz = avgFrameNs > 0 ? 1e9 / avgFrameNs : 0.0;
            info.screenText = "SCREEN " + std::to_string(outW) + "X" + std::to_string(outH);
            info.planText = plan ? upper(toString(gd.scale)) + " " + std::to_string(plan->game.w) + "X" +
                                       std::to_string(plan->game.h)
                                 : std::string("NO PLAN");
            info.exitProgress = exitProgress;
            drawTestCard(cardFrame, info);
            ++info.frame;
            SDL_UpdateTexture(tex, nullptr, cardPixels.data(), kCardWidth * 4);
        }

        Overlay ov;
        // Show the hold bar only once it is clearly a hold, not a press.
        if (hold1.progress > 0.08) {
            ov.holdProgress = hold1.progress;
            ov.holdLabel = "KEEP HOLDING 1P: BACK TO LIBRARY";
        } else if (hold2.progress > 0.08 && machine) {
            ov.holdProgress = hold2.progress;
            ov.holdLabel = "KEEP HOLDING 2P: RESTART GAME";
        }
        // The game owns the screen: the controls note only appears when
        // Player 1 has nothing to play with.
        if (machine && now - startedNs < 6'000'000'000ULL && !controls.logical()[0].connected) {
            ov.lines.push_back("P1: " + controls.describe(0));
            ov.lines.push_back("P2: " + controls.describe(1));
            ov.lines.push_back("1P/2P: COIN+START   PRESS TWICE: VOLUME -/+   HOLD 5S: 1P LIBRARY, 2P RESTART");
        }
        if (now < volumeShownUntil) ov.volume = volume;
        if (now < stateShownUntil) ov.lines.push_back(stateMessage);
        presenter->draw(tex, plan ? &*plan : nullptr, rotation, ov);

        ++presented;
        if (opt.frames > 0 && static_cast<long long>(presented) >= opt.frames) {
            exitReason = "frames";
            running = false;
            if (!opt.screenshot.empty()) {
                if (SDL_Surface* shot = SDL_RenderReadPixels(renderer, nullptr)) {
                    if (!SDL_SaveBMP(shot, opt.screenshot.c_str()))
                        log::warn(std::string("screenshot failed: ") + SDL_GetError());
                    SDL_DestroySurface(shot);
                }
            }
        }
        SDL_RenderPresent(renderer);

        // Guard against a display that ignores vsync (and headless runs).
        const Uint64 spent = SDL_GetTicksNS() - now;
        if (!unpaced && spent < minLoopNs) SDL_DelayPrecise(minLoopNs - spent);
    }

    if (opt.audioReport) {
        const double half = audioCount ? static_cast<double>(audioCount) / 2.0 : 1.0;
        std::printf("audio: %lld samples, rms %.1f, peak %d\n", audioCount,
                    audioCount ? std::sqrt(audioSumSq / static_cast<double>(audioCount)) : 0.0, audioPeak);
        if (audio->isOpen()) std::printf("%s\n", audio->report().c_str());
        std::printf("audio sides: left rms %.1f, right rms %.1f\n", std::sqrt(audioSideSq[0] / half),
                    std::sqrt(audioSideSq[1] / half));
        if (machine && machineFrames > 240) {
            // Sample frames made per emulated second (after the first 2 s,
            // which may include a boot), against the rate the machine
            // declares: they must agree, or the sound plays at the wrong speed
            // and pitch.
            const double seconds = static_cast<double>(machineFrames - 120) / gameHz;
            const double produced = static_cast<double>(audioCount - audioCountAt120) / 2.0 / seconds;
            const int declared = machine->audioSampleRate();
            std::printf("audio rate: declared %d Hz, produced %.1f Hz per emulated second (%+.2f%%), game %.4f Hz\n",
                        declared, produced, (produced / declared - 1.0) * 100.0, gameHz);
            if (opt.paced) {
                // Real time: emulated frames per second of wall-clock time,
                // after the first 2 s, against the machine's own frame rate.
                const double wall = static_cast<double>(SDL_GetTicksNS() - frame120Ns) / 1e9;
                const double fps = static_cast<double>(machineFrames - 120) / wall;
                std::printf("speed: %.3f frames per second against %.3f (%+.2f%%)\n", fps, gameHz,
                            (fps / gameHz - 1.0) * 100.0);
            }
        }
    }
    if (opt.mode == Mode::Game && machine) {
        if (keeper) keeper->flush(*machine);
        saveNvram(paths, setName, *machine);
    }
    log::info("exit: " + exitReason);
    if (machine && machineFrames > 0) {
        char b[200];
        std::snprintf(b, sizeof b, "performance: %lld frames, %ld slower than the game's %.2f Hz (%.1f%%), longest %.0f ms",
                      static_cast<long long>(machineFrames), slowFrames, gameHz,
                      100.0 * static_cast<double>(slowFrames) / static_cast<double>(machineFrames),
                      static_cast<double>(longestFrameNs) / 1e6);
        log::info(b);
    }
    ipc.send("exit " + exitReason);
    machine.reset();
    // SDL objects must go before SDL_Quit.
    audio.reset();
    controlsPtr.reset();
    presenter.reset();
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Persistent high scores: the files and resets, the keeper that restores and saves score tables held in
// RAM, and every hiscore.dat address Zen1 carries checked against its board's memory map.
#include "c1942.hpp"
#include "cps1.hpp"
#include "dkong.hpp"
#include "galaxian.hpp"
#include "neogeo.hpp"
#include "pacman.hpp"
#include "zen1/emu/games.hpp"
#include "zen1/emu/high_score_keeper.hpp"
#include "zen1/high_scores.hpp"
#include "zen1_test.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <unistd.h>

using namespace zen1;
namespace fs = std::filesystem;

namespace {
fs::path tempSaves(const char* tag) {
    const auto d = fs::temp_directory_path() / (std::string("zen1-hi-") + tag + "-" + std::to_string(::getpid()));
    fs::remove_all(d);
    fs::create_directories(d);
    return d / "Saves";
}
void put(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << s;
}

// A board that is only RAM: 0x1000-0x1fff work RAM, 0x2000-0x2fff video.
struct Board final : emu::Machine {
    std::map<std::uint32_t, std::uint8_t> ram;
    emu::VideoInfo video() const override { return {}; }
    int audioSampleRate() const override { return 48000; }
    void reset() override { ram.clear(); }
    void setInput(const emu::CabinetInput&) override {}
    void runFrame() override {}
    const std::uint32_t* frame() const override { return nullptr; }
    void takeAudio(std::vector<std::int16_t>&) override {}
    bool peekRam(std::uint32_t a, std::uint8_t& v) const override {
        if (a < 0x1000 || a >= 0x3000) return false;
        const auto it = ram.find(a);
        v = it == ram.end() ? 0 : it->second;
        return true;
    }
    bool pokeRam(std::uint32_t a, std::uint8_t v) override { ram[a] = v; return true; }
    bool displayRam(std::uint32_t a) const override { return a >= 0x2000; }
    // What the game does when it starts: its factory table, and the score on screen.
    void factory() {
        ram[0x1000] = 0x10; ram[0x1001] = 0x00; ram[0x1002] = 0x20;
        ram[0x2000] = 0x31;
    }
    int score() { return ram[0x1001]; }
};
const std::vector<emu::ScoreRange> kRanges = {{0x1000, 3, 0x10, 0x20}, {0x2000, 1, 0x31, 0x31}};

void run(emu::HighScoreKeeper& k, Board& b, int frames, bool playing = false) {
    for (int i = 0; i < frames; ++i) k.frame(b, playing);
}
}  // namespace

TEST("High scores: a new score is saved by itself and comes back at the next start") {
    const auto saves = tempSaves("roundtrip");
    const auto file = scores::tableFile(saves, "game");
    {
        Board b;
        emu::HighScoreKeeper k(file, kRanges);
        b.factory();
        run(k, b, 100);
        CHECK(!fs::exists(file));       // nobody has played: nothing is recorded
        run(k, b, 1, true);             // coin
        run(k, b, 100);
        CHECK(!fs::exists(file));       // played, but the table is still the factory one
        b.ram[0x1001] = 0x55;           // a new high score
        run(k, b, 70);
        CHECK(fs::exists(file));        // written while the game is still running (no exit needed)
    }
    Board b;
    emu::HighScoreKeeper k(file, kRanges);
    run(k, b, 100);                     // the game has not set its table up yet: left alone
    CHECK_EQ(b.score(), 0);
    b.factory();
    run(k, b, 40);
    CHECK_EQ(b.score(), 0x55);
}

TEST("High scores: a table the game sets up a second time during start-up gets the saved one again") {
    const auto saves = tempSaves("twice");
    const auto file = scores::tableFile(saves, "game");
    scores::writeTable(file, {0x10, 0x99, 0x20, 0x31});
    Board b;
    emu::HighScoreKeeper k(file, kRanges);
    b.factory();
    run(k, b, 40);
    CHECK_EQ(b.score(), 0x99);
    b.ram.clear();
    run(k, b, 10);
    b.factory();
    run(k, b, 40);
    CHECK_EQ(b.score(), 0x99);
    run(k, b, 1, true);
    b.ram[0x1001] = 0x11;               // once somebody plays, the game's memory is the truth
    run(k, b, 100);
    CHECK_EQ(b.score(), 0x11);
}

TEST("High scores: leaving at once still writes; screen changes and cleared RAM do not") {
    const auto saves = tempSaves("flush");
    const auto file = scores::tableFile(saves, "game");
    Board b;
    emu::HighScoreKeeper k(file, kRanges);
    b.factory();
    run(k, b, 40);
    run(k, b, 1, true);
    b.ram[0x2000] = 0x77;               // only the screen copy changed
    run(k, b, 400);
    k.flush(b);
    CHECK(!fs::exists(file));
    b.ram[0x1001] = 0x42;
    run(k, b, 2);                       // not settled yet
    CHECK(!fs::exists(file));
    k.flush(b);
    const auto t = scores::readTable(file, 4);
    CHECK(t.has_value());
    CHECK_EQ(int((*t)[1]), 0x42);
    b.ram.clear();                      // a reset clearing RAM must not replace the table with zeros
    run(k, b, 400);
    k.flush(b);
    CHECK_EQ(int((*scores::readTable(file, 4))[1]), 0x42);
}

TEST("High scores: loading a save state does not bring back an older table") {
    const auto saves = tempSaves("state");
    const auto file = scores::tableFile(saves, "game");
    scores::writeTable(file, {0x10, 0x88, 0x20, 0x31});
    Board b;
    emu::HighScoreKeeper k(file, kRanges);
    b.factory();
    run(k, b, 40);
    b.factory();                        // the state holds the factory table
    k.stateLoaded();
    run(k, b, 40);
    CHECK_EQ(b.score(), 0x88);
}

TEST("High scores: a damaged or wrong-sized file is set aside, not used") {
    const auto saves = tempSaves("damaged");
    const auto file = scores::tableFile(saves, "game");
    CHECK(scores::writeTable(file, {1, 2, 3, 4}));
    CHECK(scores::readTable(file, 4).has_value());
    CHECK(!scores::readTable(file, 5).has_value());
    CHECK(!fs::exists(file));
    CHECK(fs::exists(fs::path(file.string() + ".damaged")));
    put(file, "not a table");
    CHECK(!scores::readTable(file, 4).has_value());
    CHECK(!fs::exists(file));
    CHECK(!scores::readTable(file, 4).has_value());  // missing: simply no table
}

TEST("High scores: resetting one game or all leaves saves, save states and other games alone") {
    const auto saves = tempSaves("reset");
    const auto dir = scores::directory(saves);
    const auto root = saves.parent_path();
    for (const auto* s : {"pacman", "mslug", "mslug6", "superdbz", "ssf2"}) put(scores::tableFile(saves, s), "x");
    put(scores::memoryFile(saves, "mslug"), "x");
    put(dir / "Atomiswave" / "reicast" / "mslug6.zip.nvmem", "x");
    put(dir / "System256" / "arcadesaves" / "superdbz.backupram", "x");
    const std::vector<fs::path> others = {saves / "snes-zelda.nv", saves / "sf2.nv", saves / "PS2" / "MemoryCards" / "mc0" / "save",
                                          root / "SaveStates" / "pacman.state", root / "Configurations" / "games" / "pacman.toml"};
    for (const auto& p : others) put(p, "keep");

    CHECK(scores::reset(saves, "mslug"));
    CHECK(!fs::exists(scores::tableFile(saves, "mslug")));
    CHECK(!fs::exists(scores::memoryFile(saves, "mslug")));
    CHECK(fs::exists(scores::tableFile(saves, "mslug6")));  // a longer name is another game
    CHECK(fs::exists(dir / "Atomiswave" / "reicast" / "mslug6.zip.nvmem"));
    CHECK(fs::exists(scores::tableFile(saves, "pacman")));
    CHECK(scores::reset(saves, "mslug6"));
    CHECK(!fs::exists(dir / "Atomiswave" / "reicast" / "mslug6.zip.nvmem"));
    CHECK(fs::exists(dir / "System256" / "arcadesaves" / "superdbz.backupram"));
    CHECK(scores::reset(saves, "superdbz"));
    CHECK(!fs::exists(dir / "System256" / "arcadesaves" / "superdbz.backupram"));
    CHECK(!scores::reset(saves, "../sf2"));

    CHECK(scores::resetAll(saves));
    CHECK(!fs::exists(dir));
    for (const auto& p : others) CHECK(fs::exists(p));
    CHECK(scores::resetAll(saves));  // nothing to reset is fine
}

TEST("High scores: every table address Zen1 carries is memory on its board") {
    // Machines with empty ROMs: only their memory maps are used here.
    const auto blank = [](std::initializer_list<std::pair<const char*, std::size_t>> sizes) {
        emu::RegionMap r;
        for (const auto& [name, n] : sizes) r[name].assign(n, 0);
        return r;
    };
    std::map<std::string, std::unique_ptr<emu::Machine>> boards;
    const emu::GameInfo info;
    boards["Namco Pac-Man"] = std::make_unique<pacman::PacmanMachine>(
        info, pacman::Variant::Pacman, blank({{"maincpu", 0x20000}, {"proms", 0x120}, {"gfx1", 0x2000}, {"namco", 0x200}}), 0xc9);
    boards["Namco Galaxian"] = std::make_unique<galaxian::GalaxianMachine>(
        info, blank({{"maincpu", 0x4000}, {"gfx1", 0x1000}, {"proms", 0x20}}), std::array<std::uint8_t, 3>{0, 0, 0});
    const std::pair<const char*, galaxian::Board> konami[] = {{"Konami Frogger", galaxian::Board::Frogger},
                                                             {"Konami Scramble", galaxian::Board::Scramble},
                                                             {"Konami Super Cobra", galaxian::Board::SuperCobra}};
    for (const auto& [name, b] : konami)
        boards[name] = std::make_unique<galaxian::GalaxianMachine>(
            info, blank({{"maincpu", 0x8000}, {"audiocpu", 0x2000}, {"gfx1", 0x1000}, {"proms", 0x20}}),
            std::array<std::uint8_t, 3>{0, 0, 0}, b);
    boards["Capcom 1942"] = std::make_unique<c1942::C1942Machine>(
        *emu::findGame("1942"),
        blank({{"maincpu", 0x20000}, {"audiocpu", 0x4000}, {"chars", 0x2000}, {"tiles", 0xc000}, {"sprites", 0x10000},
               {"proms", 0x300}, {"charprom", 0x100}, {"tileprom", 0x100}, {"sprprom", 0x100}, {"irqprom", 0x100}}),
        std::array<std::uint8_t, 2>{0xf7, 0xff});
    boards["Nintendo Donkey Kong"] = std::make_unique<dkong::DkongMachine>(
        *emu::findGame("dkong"),
        blank({{"maincpu", 0x5000}, {"soundcpu", 0x1800}, {"gfx1", 0x1000}, {"gfx2", 0x2000}, {"proms", 0x300}}));
    const auto cps = blank({{"maincpu", 0x400000}, {"gfx", 0x200000}, {"audiocpu", 0x50000}, {"oki", 0x40000}, {"key", 20}});
    boards["Capcom CPS-1"] = std::make_unique<cps1::Cps1Machine>(*cps1::findGameDef("sf2"), cps);
    boards["Capcom CPS-1 (QSound)"] = std::make_unique<cps1::Cps1Machine>(*cps1::findGameDef("sf2"), cps);
    boards["Capcom CPS-2"] = std::make_unique<cps1::Cps1Machine>(*cps1::findGameDef("sfa3"), cps);
    boards["SNK Neo Geo MVS"] = std::make_unique<neogeo::NeoGeoMachine>(
        info, blank({{"maincpu", 0x100000}, {"bios", 0x20000}, {"fixed", 0x20000}, {"fixedbios", 0x20000}, {"zoomy", 0x20000},
                     {"audiobios", 0x20000}, {"audiocpu", 0x20000}, {"adpcma", 0x100000}, {"sprites", 0x100000}}));

    std::map<std::string, int> covered;
    std::string bad;
    for (const auto& g : emu::supportedGames()) {
        const auto ranges = emu::scoreRanges(g.set);
        if (ranges.empty()) continue;
        ++covered[g.system];
        auto& m = boards[g.system];
        if (!m) { bad += " " + g.set + " (no board for " + g.system + ")"; continue; }
        for (const auto& r : ranges)
            for (std::uint32_t a = r.address; a < r.address + r.length; ++a) {
                std::uint8_t was = 0, now = 0;
                const bool ok = m->peekRam(a, was) && m->pokeRam(a, std::uint8_t(was ^ 0x5a)) && m->peekRam(a, now) &&
                                now == std::uint8_t(was ^ 0x5a) && m->pokeRam(a, was);
                if (!ok) { bad += " " + g.set; a = r.address + r.length; }
            }
    }
    CHECK_EQ(bad, std::string());
    CHECK(covered["Capcom CPS-2"] > 250);
    CHECK(covered["Capcom CPS-1"] > 120);
    CHECK_EQ(covered["Namco Pac-Man"], 3);
    CHECK_EQ(covered["Nintendo Donkey Kong"], 1);
    CHECK(emu::scoreRanges("nosuchgame").empty());
}

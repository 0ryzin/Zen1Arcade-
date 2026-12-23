// SPDX-License-Identifier: GPL-3.0-or-later
// Persistent high scores: the files and resets, the keeper that restores and saves score tables held in
// RAM, and every hiscore.dat address Zen1 carries checked against its board's memory map.
#include "library_scan.hpp"
#include "consoles.hpp"
#include "c1942.hpp"
#include "cps1.hpp"
#include "dkong.hpp"
#include "galaxian.hpp"
#include "neogeo.hpp"
#include "pacman.hpp"
#include "zen1/emu/games.hpp"
#include "zen1/emu/high_score_keeper.hpp"
#include "zen1/emu/zip.hpp"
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
const std::vector<scores::Block> kWhere = {{0x1000, 3}, {0x2000, 1}};
const std::vector<std::uint8_t> kFactory = {0x10, 0x00, 0x20, 0x31};
std::vector<std::uint8_t> saved(const fs::path& file) {
    scores::finishBackground();
    const auto t = scores::readTable(file, kWhere);
    return t ? t->scores : std::vector<std::uint8_t>{};
}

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
        scores::finishBackground();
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
    scores::writeTable(file, {kWhere, {0x10, 0x99, 0x20, 0x31}, kFactory});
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
    CHECK_EQ(saved(file).size(), size_t(4));
    CHECK_EQ(int(saved(file).at(1)), 0x42);
    b.ram.clear();                      // a reset clearing RAM must not replace the table with zeros
    run(k, b, 400);
    k.flush(b);
    CHECK_EQ(int(saved(file).at(1)), 0x42);
}

TEST("High scores: loading a save state does not bring back an older table") {
    const auto saves = tempSaves("state");
    const auto file = scores::tableFile(saves, "game");
    scores::writeTable(file, {kWhere, {0x10, 0x88, 0x20, 0x31}, kFactory});
    Board b;
    emu::HighScoreKeeper k(file, kRanges);
    b.factory();
    run(k, b, 40);
    b.factory();                        // the state holds the factory table
    k.stateLoaded();
    run(k, b, 40);
    CHECK_EQ(b.score(), 0x88);
}

TEST("High scores: a damaged file is set aside and the one before it used") {
    const auto saves = tempSaves("damaged");
    const auto file = scores::tableFile(saves, "game");
    CHECK(scores::writeTable(file, {kWhere, {1, 2, 3, 4}, kFactory}));
    CHECK(scores::writeTable(file, {kWhere, {5, 6, 7, 8}, kFactory}));
    CHECK_EQ(int(saved(file).at(0)), 5);
    put(file, "not a table");
    CHECK_EQ(int(saved(file).at(0)), 1);
    CHECK(fs::exists(fs::path(file.string() + ".damaged")));
    CHECK(!scores::readTable(scores::tableFile(saves, "other"), kWhere).has_value());  // missing: simply no table
}

TEST("High scores: a table survives a later version's different definition of the same memory") {
    const auto saves = tempSaves("convert");
    const auto file = scores::tableFile(saves, "game");
    CHECK(scores::writeTable(file, {kWhere, {1, 2, 3, 4}, kFactory}));
    const auto t = scores::readTable(file, {{0x2000, 1}, {0x1001, 2}});
    CHECK(t.has_value());
    CHECK(t->scores == (std::vector<std::uint8_t>{4, 2, 3}));
    CHECK(t->factory == (std::vector<std::uint8_t>{0x31, 0x00, 0x20}));
    CHECK(!scores::readTable(file, {{0x1000, 9}}).has_value());  // other memory: not used, not thrown away
    CHECK(fs::exists(fs::path(file.string() + ".previous")));
}

TEST("High scores: the saved table is back in the very frame the factory table appears") {
    const auto saves = tempSaves("early");
    const auto file = scores::tableFile(saves, "game");
    scores::writeTable(file, {kWhere, {0x10, 0x77, 0x20, 0x31}, kFactory});
    Board b;
    emu::HighScoreKeeper k(file, kRanges);
    run(k, b, 3);
    b.factory();
    run(k, b, 1);
    CHECK_EQ(b.score(), 0x77);
}

TEST("High scores: a game that restarts itself does not lose its table") {
    const auto saves = tempSaves("selfreset");
    const auto file = scores::tableFile(saves, "game");
    Board b;
    emu::HighScoreKeeper k(file, kRanges);
    b.factory();
    run(k, b, 40);
    run(k, b, 1, true);
    b.ram[0x1001] = 0x66;
    run(k, b, 400);
    b.factory();                        // the test menu was left, or the watchdog struck
    run(k, b, 40);
    CHECK_EQ(b.score(), 0x66);
    k.flush(b);
    CHECK_EQ(int(saved(file).at(1)), 0x66);
}

TEST("High scores: addresses borrowed from another revision are only used over the exact table seen before") {
    const auto saves = tempSaves("exact");
    const auto file = scores::tableFile(saves, "game");
    scores::writeTable(file, {kWhere, {0x10, 0x77, 0x20, 0x31}, kFactory});
    emu::ScoreDefinition def{kRanges, {}, true};
    Board b;
    emu::HighScoreKeeper k(file, def);
    b.factory();
    b.ram[0x1001] = 0x01;               // the check bytes agree, the rest does not
    run(k, b, 1000);
    CHECK_EQ(b.score(), 0x01);
    b.factory();
    run(k, b, 2);
    CHECK_EQ(b.score(), 0x77);
}

TEST("High scores: a clean start shows scores of zero, and a reset returns to it") {
    const auto saves = tempSaves("clean");
    const auto file = scores::tableFile(saves, "game");
    emu::ScoreDefinition def{kRanges, {{0x1001, 1}}, false};
    Board b;
    b.factory();
    b.ram[0x1001] = 0x50;               // a factory score
    {
        emu::HighScoreKeeper k(file, def);
        run(k, b, 40);
        CHECK_EQ(b.score(), 0);
        CHECK(!fs::exists(file));       // nobody has played
        run(k, b, 1, true);
        b.ram[0x1001] = 0x01;           // the first score, however low, counts
        k.flush(b);
        CHECK_EQ(int(saved(file).at(1)), 1);
    }
    CHECK(scores::reset(saves, "game"));
    b.factory();
    b.ram[0x1001] = 0x50;
    emu::HighScoreKeeper k(file, def);
    run(k, b, 1);                       // the factory table is known from before: no wait
    CHECK_EQ(b.score(), 0);
}

TEST("High scores: Street Fighter II style tables are recognised and zeroed; anything else is left alone") {
    const emu::ScoreDefinition def{{{0x100, 40, 0, 0x20}, {0x200, 4, 0, 0}}, {}};
    std::vector<std::uint8_t> t;
    for (int i = 0; i < 5; ++i)
        for (int c : {0, 5 - i, 0, 0, int('A'), int('B'), 'C' + i, int(' ')}) t.push_back(std::uint8_t(c));
    for (int c : {0, 5, 0, 0}) t.push_back(std::uint8_t(c));
    const auto z = emu::cleanTable(def, t);
    CHECK_EQ(z.size(), size_t(44));
    CHECK_EQ(int(z.at(1)), 0);
    CHECK_EQ(int(z.at(4)), int('A'));
    CHECK_EQ(int(z.at(41)), 0);
    auto other = t;
    other[41] = 9;                      // the "high score" is not the first score: not that kind of table
    CHECK(emu::cleanTable(def, other).empty());
    other = t;
    other[8] = 0x7b;                    // not decimal
    CHECK(emu::cleanTable(def, other).empty());
}

TEST("High scores: definitions can be added without a new build, in hiscore.dat format") {
    const std::string text = "; mine\nnewgame:\nnewgamea:\n@:maincpu,program,ff1000,30,00,20\n@zero,ff1000,4\n\nother:\n@:maincpu,program,10,1,1,1\n";
    const auto def = emu::parseScoreDefinition(text, "newgame");
    CHECK(def.has_value());
    CHECK_EQ(def->ranges.size(), size_t(1));
    CHECK_EQ(def->ranges.at(0).address, 0xff1000u);
    CHECK_EQ(def->zero.size(), size_t(1));
    CHECK(emu::parseScoreDefinition(text, "newgamea").has_value());
    CHECK(!emu::parseScoreDefinition(text, "newgam").has_value());
    CHECK(!emu::parseScoreDefinition("bad:\n@:maincpu,program,xyz,1,1,1\n", "bad").has_value());
    const auto saves = tempSaves("user");
    put(saves / "hiscore.dat", text);
    CHECK_EQ(emu::scoreDefinition("newgame", saves / "hiscore.dat").ranges.size(), size_t(1));
    CHECK(emu::scoreDefinition("newgame").empty());
    CHECK_EQ(emu::scoreDefinition("dkong", saves / "hiscore.dat").ranges.size(), size_t(8));
    // Zen1's own additions
    CHECK_EQ(emu::scoreDefinition("nes-9e4e9cc2").ranges.size(), size_t(1));
    CHECK(emu::scoreDefinition("ssf2h").exact);
    CHECK_EQ(emu::scoreDefinition("ssf2h").ranges.size(), emu::scoreDefinition("ssf2").ranges.size());
    CHECK(emu::scoreDefinition("mslug2").empty());  // battery memory
}

TEST("High scores: NES Pac-Man is known by its program, so another release or dump keeps scores too") {
    const auto dir = tempSaves("nesfamily");
    const auto cart = [&](const std::string& name, const std::string& program) {
        std::string rom(16 + 16384 + 8192, '\0');
        rom.replace(0, 4, "NES\x1a");
        rom[4] = 1;
        rom[5] = 1;
        rom.replace(300, program.size(), program);
        put(dir / name, rom);
        return dir / name;
    };
    const auto other = cart("Pac-Man (other release).nes", "HIROKI AOYAGI\xaaU");
    CHECK_EQ(consoles::cartridgeFamily(other), std::string("nes-namco-pacman"));
    CHECK_EQ(engine::cartridgeScores(other, {}).ranges.size(), size_t(1));
    CHECK_EQ(engine::cartridgeScores(other, {}).ranges.at(0).address, 0x52u);
    CHECK_EQ(engine::cartridgeScores(other, {}).zero.size(), size_t(1));
    // Renaming it changes nothing; some other cartridge is not mistaken for it, whatever its name.
    fs::rename(other, dir / "renamed.nes");
    CHECK_EQ(engine::cartridgeScores(dir / "renamed.nes", {}).ranges.size(), size_t(1));
    const auto not_it = cart("pacman.nes", "HIROKI SOMEBODY");
    CHECK_EQ(consoles::cartridgeFamily(not_it), std::string());
    CHECK(engine::cartridgeScores(not_it, {}).empty());
    const auto json = engine::scanJson(dir);
    CHECK(json.find("\"family\":\"nes-namco-pacman\"") != std::string::npos);
}

namespace {
std::vector<std::uint8_t> neoGeoRam(std::uint8_t score) {
    std::vector<std::uint8_t> d(0x10010, 0);
    const char ok[] = "BACKUP RAM OK !";
    std::copy(ok, ok + 15, d.begin() + 0x10);
    d[0x3b] = 3;                                             // coinage
    d[0x124] = 0x02; d[0x125] = 0x01;                        // NGH 0201 in block 0
    for (int i = 1; i < 8; ++i) d[0x126 + 4u * unsigned(i)] = d[0x127 + 4u * unsigned(i)] = 0xff;
    d[0x22a] = 7;                                            // the game's soft DIPs
    d[0x330] = score;
    return d;
}
}  // namespace

TEST("High scores: resetting a Neo Geo game clears its score block and keeps coins and difficulty") {
    const auto saves = tempSaves("neogeo");
    CHECK(scores::writeFileSafely(scores::memoryFile(saves, "mslug"), neoGeoRam(0x99)));
    CHECK(scores::reset(saves, "mslug"));                    // no clean block known yet: left for the engine to do
    CHECK(fs::exists(scores::resetMark(saves, "mslug")));
    std::vector<std::uint8_t> clean(scores::kNeoGeoBlock, 0);
    clean[0x10] = 0x11;
    CHECK(scores::writeFileSafely(scores::cleanFile(saves, "mslug"), clean));
    CHECK(scores::reset(saves, "mslug"));
    CHECK(scores::readFile(scores::memoryFile(saves, "mslug")) == neoGeoRam(0x11));  // that and nothing else
    CHECK(!scores::neoGeoBlock(std::vector<std::uint8_t>(0x10000, 0)).has_value());
}

TEST("High scores: resetting one game or all leaves saves, settings and other games alone") {
    const auto saves = tempSaves("reset");
    const auto dir = scores::directory(saves);
    const auto root = saves.parent_path();
    for (const auto* s : {"pacman", "ssf2", "ssf2t", "nes-9e4e9cc2"}) put(scores::tableFile(saves, s), "x");
    const std::vector<fs::path> others = {saves / "snes-zelda.nv", saves / "PS2" / "MemoryCards" / "mc0" / "save",
                                          saves / "System256" / "arcadesaves" / "superdbz.backupram", scores::memoryFile(saves, "ssf2"),
                                          scores::cleanFile(saves, "mslug"), dir / "Atomiswave" / "reicast" / "mslug6.zip.nvmem2",
                                          root / "SaveStates" / "pacman.state", root / "Configurations" / "games" / "pacman.toml"};
    for (const auto& p : others) put(p, "keep");
    CHECK(scores::reset(saves, "ssf2"));
    CHECK(!fs::exists(scores::tableFile(saves, "ssf2")));
    CHECK(fs::exists(scores::tableFile(saves, "ssf2t")));    // a longer name is another game
    CHECK(fs::exists(scores::tableFile(saves, "pacman")));
    CHECK(!scores::reset(saves, "../sf2"));
    CHECK(scores::resetAll(saves));
    for (const auto* s : {"pacman", "ssf2t", "nes-9e4e9cc2"}) CHECK(!fs::exists(scores::tableFile(saves, s)));
    for (const auto& p : others) CHECK(fs::exists(p));
    CHECK(scores::resetAll(saves));  // nothing to reset is fine
}

TEST("High scores: Metal Slug 6's ranking is cleared only when every checksum agrees") {
    std::vector<std::uint8_t> d(0x20000, 0);
    const auto crc = [&](std::size_t a, std::size_t n) { return emu::crc32(d.data() + a, n); };
    const auto put32 = [&](std::size_t a, std::uint32_t v) { for (int i = 0; i < 4; ++i) d[a + unsigned(i)] = std::uint8_t(v >> (8 * i)); };
    for (std::size_t i = 0x204a; i < 0x2706; ++i) d[i] = std::uint8_t(i);
    d[0x2030] = 3;                                           // operator settings
    put32(0x80 + 0x1c, crc(0x204a, 0x35e));
    put32(0x80 + 0x20, crc(0x23a8, 0x35e));
    put32(0x80 + 0x48, 5);
    auto wrong = d;
    CHECK(!scores::cleanAtomiswave("mslug6", wrong.data(), wrong.size()));  // header without its CRC
    CHECK(wrong == d);
    put32(0x80 + 0x44, crc(0x80, 0x44));
    CHECK(!scores::cleanAtomiswave("kofxi", d.data(), d.size()));
    CHECK(scores::cleanAtomiswave("mslug6", d.data(), d.size()));
    CHECK_EQ(int(d[0x204a + 251]), 0);
    CHECK_EQ(int(d[0x204a + 255]), int('A'));
    CHECK_EQ(int(d[0x2030]), 3);
    CHECK(crc(0x80, 0x44) == (d[0xc4] | d[0xc5] << 8 | d[0xc6] << 16 | std::uint32_t(d[0xc7]) << 24));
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
    CHECK_EQ(covered["Capcom CPS-2"], 284);  // all but Ring of Destruction
    CHECK_EQ(covered["Capcom CPS-1"], 136);
    CHECK_EQ(covered["Konami Frogger"], 5);
    CHECK_EQ(covered["Namco Pac-Man"], 3);
    CHECK_EQ(covered["Nintendo Donkey Kong"], 1);
    CHECK(emu::scoreRanges("nosuchgame").empty());
}

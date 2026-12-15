// SPDX-License-Identifier: GPL-3.0-or-later
// Game collections: folder rules, the library scan's collection fields, the
// collage layout and which games fill it. The Qt drawing and the QML views
// are checked by the build server's screenshots and launch tests.
#include "library_scan.hpp"
#include "zen1/collections.hpp"
#include "zen1/emu/known_games.hpp"
#include "zen1_test.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <string>

namespace fs = std::filesystem;
using namespace zen1;

namespace {

// A tiny NES cartridge (iNES header, 16 KB PRG, 8 KB CHR): a recognised game.
void writeNes(const fs::path& p) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    const char hdr[16] = {'N', 'E', 'S', 0x1a, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    f.write(hdr, 16);
    std::string body(0x4000 + 0x2000, '\0');
    f.write(body.data(), static_cast<std::streamsize>(body.size()));
}
void writeText(const fs::path& p, const std::string& s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << s;
}

struct Scan {
    std::vector<std::string> collections;
    std::map<std::string, std::string> collectionOf;  // file name -> collection
    std::map<std::string, std::string> status;        // file name -> status
};
Scan scan(const fs::path& games) {
    const std::string j = engine::scanJson(games);
    Scan s;
    std::smatch m;
    if (std::regex_search(j, m, std::regex("\"collections\":\\[([^\\]]*)\\]"))) {
        const std::string list = m[1];
        const std::regex name("\"([^\"]*)\"");
        for (std::sregex_iterator it(list.begin(), list.end(), name), end; it != end; ++it)
            s.collections.push_back((*it)[1]);
    }
    const std::regex entry("\\{[^{}]*\"zip\":\"([^\"]*)\"[^{}]*\\}");
    for (std::sregex_iterator it(j.begin(), j.end(), entry), end; it != end; ++it) {
        const std::string e = (*it)[0], zip = (*it)[1];
        if (zip.empty()) continue;
        std::smatch c, st;
        std::regex_search(e, c, std::regex("\"collection\":\"([^\"]*)\""));
        std::regex_search(e, st, std::regex("\"status\":\"([^\"]*)\""));
        s.collectionOf[fs::path(zip).filename().string()] = c[1];
        s.status[fs::path(zip).filename().string()] = st[1];
    }
    return s;
}

fs::path freshDir(const char* name) {
    const fs::path d = fs::temp_directory_path() / name;
    fs::remove_all(d);
    fs::create_directories(d / "Games");
    return d / "Games";
}

}  // namespace

TEST("Collections: the folder directly inside Games is a file's collection") {
    const fs::path g = "/data/Zen1Arcade/Games";
    CHECK_EQ(collections::folderOf(g, g / "pacman.zip"), std::string());
    CHECK_EQ(collections::folderOf(g, g / "Street Fighter Collection" / "sf2.zip"), std::string("Street Fighter Collection"));
    CHECK_EQ(collections::folderOf(g, g / "Street Fighter Collection" / "Alpha" / "sfa.zip"),
             std::string("Street Fighter Collection"));  // nested folders belong to the top one
    CHECK_EQ(collections::folderOf(fs::path("/data/Zen1Arcade/Games/"), g / "Metal Slug" / "mslug3.zip"), std::string("Metal Slug"));
    CHECK_EQ(collections::folderOf(g, "/elsewhere/sf2.zip"), std::string());
    CHECK_EQ(collections::folderOf(g, g / "BIOS" / "neogeo.zip"), std::string());
    CHECK_EQ(collections::folderOf(g, g / "bios" / "neogeo.zip"), std::string());
    CHECK_EQ(collections::folderOf(g, g / ".trash" / "sf2.zip"), std::string());
}

TEST("Collections: a folder needs a recognised game, and a per-game MAME folder is not one") {
    using collections::Member;
    CHECK(collections::isCollection("Fighters", {{"sf2", true}, {"ssf2", true}}));
    CHECK(collections::isCollection("Fighters", {{"sf2", true}, {"junk", false}}));
    CHECK(!collections::isCollection("Junk", {{"readme", false}, {"x", false}}));
    CHECK(!collections::isCollection("Empty", {}));
    CHECK(!collections::isCollection("sf2", {{"sf2", true}}));          // Games/sf2/sf2.zip
    CHECK(!collections::isCollection("SuperDBZ", {{"superdbz", true}}));  // case-blind
    CHECK(collections::isCollection("sf2", {{"sf2", true}, {"sf2ce", true}}));  // two games: a collection
    CHECK(!collections::isCollection("", {{"sf2", true}}));
}

TEST("Collections: collage panels tile the square, and pictures keep their shape") {
    for (int n = 1; n <= 4; ++n) {
        const auto r = collections::collageLayout(n);
        CHECK_EQ(static_cast<int>(r.size()), n);
        double area = 0;
        for (const auto& p : r) {
            area += p.w * p.h;
            CHECK(p.x >= 0 && p.y >= 0 && p.x + p.w <= 1.0 + 1e-9 && p.y + p.h <= 1.0 + 1e-9);
        }
        CHECK(std::abs(area - 1.0) < 1e-9);  // no gaps, no overlap
    }
    CHECK(collections::collageLayout(0).empty());
    CHECK_EQ(collections::collageLayout(9).size(), static_cast<size_t>(4));
    // A tall flyer in a square panel: full height, centred, same shape.
    const auto f = collections::fitInside(300, 400, {0, 0, 256, 256});
    CHECK(std::abs(f.h - 256) < 1e-9 && std::abs(f.w - 192) < 1e-9 && std::abs(f.x - 32) < 1e-9);
    CHECK(std::abs(f.w / f.h - 300.0 / 400.0) < 1e-9);
    const auto w = collections::fitInside(640, 224, {256, 0, 256, 512});
    CHECK(std::abs(w.w - 256) < 1e-9 && std::abs(w.w / w.h - 640.0 / 224.0) < 1e-9 && w.x == 256);
}

TEST("Collections: the collage uses four different games, those with artwork first") {
    using V = std::vector<int>;
    CHECK(collections::collageChoice({true, true, true, true, true}) == (V{0, 1, 2, 3}));
    CHECK(collections::collageChoice({false, true, false, true, true, true}) == (V{1, 3, 4, 5}));
    CHECK(collections::collageChoice({false, true, false}) == (V{1, 0, 2}));  // fewer than four: all, fallbacks last
    CHECK(collections::collageChoice({false, false}) == (V{0, 1}));            // no artwork at all: Zen1's own marquees
    CHECK(collections::collageChoice({}).empty());
}

TEST("Collections: the collage is redrawn exactly when what it shows changes") {
    using zen1::collections::CollagePart;
    using zen1::collections::collageKey;
    const std::vector<CollagePart> base = {
        {"sf2", "Street Fighter II", "/a/Artwork/sf2.png", 1000, 5000},
        {"ssf2", "Super Street Fighter II", "/a/Artwork/ssf2.png", 2000, 6000},
        {"sf2ce", "Street Fighter II' CE", "", 0, 0},  // no artwork: Zen1's marquee
    };
    const auto k = collageKey("Street Fighter Collection", base);
    CHECK_EQ(k.size(), static_cast<size_t>(20));
    CHECK_EQ(collageKey("Street Fighter Collection", base), k);  // same contents: the cached picture is reused
    auto replaced = base;
    replaced[0].artworkTime = 1001;  // a cover replaced (newer file)
    CHECK(collageKey("Street Fighter Collection", replaced) != k);
    auto resized = base;
    resized[1].artworkSize = 6001;
    CHECK(collageKey("Street Fighter Collection", resized) != k);
    auto added = base;
    added[2].artwork = "/a/Artwork/sf2ce.png";  // artwork added for the game that had none
    added[2].artworkTime = 5;
    CHECK(collageKey("Street Fighter Collection", added) != k);
    auto fewer = base;
    fewer.pop_back();  // a game moved out
    CHECK(collageKey("Street Fighter Collection", fewer) != k);
    CHECK(collageKey("SF Collection", base) != k);  // folder renamed
    // Field boundaries cannot be confused ("ab"+"c" vs "a"+"bc").
    CHECK(collageKey("x", {{"ab", "c", "", 0, 0}}) != collageKey("x", {{"a", "bc", "", 0, 0}}));
    CHECK(collageKey("", {}) != collageKey("x", {}));
}

TEST("Collections: renaming or deleting a collection folder changes the scan, never the games") {
    namespace fs = std::filesystem;
    const auto root = fs::temp_directory_path() / "zen1-collections-rename";
    fs::remove_all(root);
    fs::create_directories(root / "Old Name");
    { std::ofstream(root / "Old Name" / "x.zip") << "x"; }
    CHECK_EQ(zen1::collections::folderOf(root, root / "Old Name" / "x.zip"), std::string("Old Name"));
    fs::rename(root / "Old Name", root / "New Name");
    CHECK_EQ(zen1::collections::folderOf(root, root / "New Name" / "x.zip"), std::string("New Name"));
    fs::rename(root / "New Name" / "x.zip", root / "x.zip");  // moved out: a loose game again
    CHECK_EQ(zen1::collections::folderOf(root, root / "x.zip"), std::string());
    fs::remove_all(root / "New Name");
    CHECK(!fs::exists(root / "New Name"));
    fs::remove_all(root);
}

TEST("Collections: the library scan groups games by folder and leaves loose games alone") {
    const fs::path g = freshDir("zen1-collections-scan");
    writeNes(g / "loose.nes");
    writeNes(g / "Platformers" / "jump.nes");
    writeNes(g / "Platformers" / "run.nes");
    writeNes(g / "Platformers" / "deeper" / "climb.nes");  // nested: still in Platformers
    writeNes(g / "Mixed Bag" / "puzzle.nes");
    writeText(g / "Mixed Bag" / "notes.zip", "not a zip");     // unrecognised file next to a game
    writeText(g / "Junk" / "mystery.zip", "not a zip");        // only unrecognised files
    fs::create_directories(g / "Empty");
    writeNes(g / "BIOS" / "notagame.nes");
    auto s = scan(g);
    CHECK((s.collections == std::vector<std::string>{"Mixed Bag", "Platformers"}));
    CHECK_EQ(s.collectionOf["loose.nes"], std::string());
    CHECK_EQ(s.collectionOf["jump.nes"], std::string("Platformers"));
    CHECK_EQ(s.collectionOf["run.nes"], std::string("Platformers"));
    CHECK_EQ(s.collectionOf["climb.nes"], std::string("Platformers"));
    CHECK_EQ(s.collectionOf["puzzle.nes"], std::string("Mixed Bag"));
    CHECK_EQ(s.collectionOf["notes.zip"], std::string("Mixed Bag"));  // shown with its folder, still unsupported
    CHECK_EQ(s.status["notes.zip"], std::string("unsupported"));
    CHECK_EQ(s.collectionOf["mystery.zip"], std::string());           // Junk makes no collection
    CHECK_EQ(s.collectionOf["notagame.nes"], std::string());
    // Every file appears exactly once.
    CHECK_EQ(s.collectionOf.size(), static_cast<size_t>(8));
    CHECK_EQ(s.status["jump.nes"], s.status["loose.nes"]);  // being in a folder changes nothing about the game

    // Renaming, emptying and deleting folders: the next scan follows the folders.
    fs::rename(g / "Platformers", g / "Jump and Run");
    fs::rename(g / "Mixed Bag" / "puzzle.nes", g / "puzzle.nes");  // moved out
    s = scan(g);
    CHECK((s.collections == std::vector<std::string>{"Jump and Run"}));
    CHECK_EQ(s.collectionOf["jump.nes"], std::string("Jump and Run"));
    CHECK_EQ(s.collectionOf["puzzle.nes"], std::string());
    CHECK_EQ(s.collectionOf["notes.zip"], std::string());  // Mixed Bag lost its only game
    fs::remove_all(g / "Jump and Run");
    s = scan(g);
    CHECK(s.collections.empty());
    CHECK_EQ(s.collectionOf.count("jump.nes"), static_cast<size_t>(0));
    fs::remove_all(g.parent_path());
}

TEST("Collections (real ROM sets, optional): arcade games in folders keep their set, BIOS and launch file") {
    // ZEN1_NEOGEO_ROMS: a folder with mslug3.zip, mslug.zip and neogeo.zip.
    const char* dir = std::getenv("ZEN1_NEOGEO_ROMS");
    if (!dir) return;
    const fs::path g = freshDir("zen1-collections-real");
    fs::copy_file(fs::path(dir) / "neogeo.zip", g / "neogeo.zip");
    fs::create_directories(g / "Metal Slug Collection");
    fs::create_symlink(fs::path(dir) / "mslug3.zip", g / "Metal Slug Collection" / "Metal Slug 3.zip");
    fs::create_symlink(fs::path(dir) / "mslug.zip", g / "Metal Slug Collection" / "mslug.zip");
    const std::string j = engine::scanJson(g);
    std::smatch m;
    CHECK(std::regex_search(j, m, std::regex("\\{\"set\":\"mslug3\",[^{}]*\\}")));
    const std::string e = m[0];
    CHECK(e.find("\"status\":\"ready\"") != std::string::npos);
    CHECK(e.find("\"bios\":\"neogeo\"") != std::string::npos);
    CHECK(e.find("\"system\":\"SNK Neo Geo MVS\"") != std::string::npos);
    CHECK(e.find("Metal Slug Collection/Metal Slug 3.zip") != std::string::npos);  // its own file, not the folder name
    CHECK(e.find("\"collection\":\"Metal Slug Collection\"") != std::string::npos);
    auto s = scan(g);
    CHECK((s.collections == std::vector<std::string>{"Metal Slug Collection"}));
    fs::remove_all(g.parent_path());
}

TEST("Library: a BIOS zip is recognised by its contents, whatever it is called") {
    const char* dir = std::getenv("ZEN1_NEOGEO_ROMS");
    if (!dir) return;  // needs a real Neo Geo BIOS zip
    namespace fs = std::filesystem;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (e.path().extension() != ".zip") continue;
        const auto bios = zen1::emu::biosSetInZip(e.path());
        const auto stem = e.path().stem().string();
        if (stem == "neogeo" || stem == "Neo Geo") CHECK_EQ(bios, std::string("neogeo"));
        if (stem.rfind("mslug", 0) == 0 || stem.rfind("Metal Slug", 0) == 0) CHECK(bios.empty());
    }
}

#include "zen1/artwork_id.hpp"

TEST("Artwork: a No-Intro DAT gives the official name for a cartridge's CRC, whatever its file is called") {
    const std::string dat = R"DAT(clrmamepro (
	name "Nintendo - Super Nintendo Entertainment System"
)

game (
	name "Super Mario World (USA)"
	region "USA"
	rom ( name "Super Mario World (USA).sfc" size 524288 crc B19ED489 md5 CDD3C8C37322978CA8669B34BC89C804 )
)

game (
	name "Star Fox (USA) (Rev 2)"
	rom ( name "Star Fox (USA) (Rev 2).sfc" size 1048576 crc 3D6E3C67 )
)
)DAT";
    const auto m = zen1::artwork::parseDatCrcs(dat);
    CHECK_EQ(m.size(), static_cast<size_t>(2));
    CHECK_EQ(m.at(0xb19ed489u), std::string("Super Mario World (USA)"));
    CHECK_EQ(*zen1::artwork::nameForCrcs(m, {0x12345678u, 0x3d6e3c67u}), std::string("Star Fox (USA) (Rev 2)"));
    CHECK(!zen1::artwork::nameForCrcs(m, {0x1u}).has_value());
    CHECK_EQ(zen1::artwork::thumbnailName("Tom & Jerry: The Movie"), std::string("Tom _ Jerry_ The Movie"));
    CHECK_EQ(zen1::artwork::datSystemName("snes"), std::string("Nintendo - Super Nintendo Entertainment System"));
    CHECK(zen1::artwork::datSystemName("ps2").empty());
}

TEST("Artwork: an arcade DAT gives each set's description (the name libretro's MAME pictures use)") {
    const std::string dat = R"DAT(clrmamepro (
	name "FBNeo - Arcade Games"
	version "1"
)

game (
	name "mslug"
	description "Metal Slug - Super Vehicle-001"
	year "1996"
	rom ( name "201-p1.p1" size 1048576 crc 08d8daa5 )
)

game (
	name "sf2ce"
	description "Street Fighter II': Champion Edition (World 920513)"
	rom ( name "x.bin" size 1 crc 00000001 )
)
)DAT";
    const auto m = zen1::artwork::parseDatDescriptions(dat);
    CHECK(m.size() == 2);
    CHECK(m.at("mslug") == "Metal Slug - Super Vehicle-001");
    CHECK(m.at("sf2ce") == "Street Fighter II': Champion Edition (World 920513)");
    CHECK(zen1::artwork::thumbnailName(m.at("sf2ce")) == "Street Fighter II'_ Champion Edition (World 920513)");
    CHECK(zen1::artwork::parseDatDescriptions("").empty());
}

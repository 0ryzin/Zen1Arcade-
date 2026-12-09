// SPDX-License-Identifier: GPL-3.0-or-later
#include "consoles.hpp"
#include "library_scan.hpp"
#include "zen1/emu/ps2.hpp"
#include "zen1/settings.hpp"
#include "zen1_test.hpp"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

using namespace zen1;
using namespace zen1::emu::ps2;

namespace {

emu::PlayerInput press(std::initializer_list<int> buttons) {
    emu::PlayerInput in;
    for (int b : buttons) in.button[static_cast<size_t>(b - 1)] = true;
    return in;
}

// A minimal ISO 9660 image: PVD at sector 16, root directory at sector 18, SYSTEM.CNF at 19.
std::filesystem::path makeIso(const std::string& name, const std::string& cnf) {
    const auto path = std::filesystem::temp_directory_path() / name;
    std::vector<unsigned char> img(20 * 2048, 0);
    unsigned char* pvd = &img[16 * 2048];
    pvd[0] = 1;
    std::memcpy(pvd + 1, "CD001", 5);
    std::memcpy(pvd + 40, "TESTDISC", 8);
    auto put32 = [](unsigned char* p, std::uint32_t v) {
        for (int i = 0; i < 4; ++i) p[i] = static_cast<unsigned char>(v >> (8 * i));
    };
    put32(pvd + 156 + 2, 18);
    put32(pvd + 156 + 10, 2048);
    unsigned char* dir = &img[18 * 2048];
    const char* fname = "SYSTEM.CNF;1";
    const unsigned nl = static_cast<unsigned>(std::strlen(fname));
    dir[0] = static_cast<unsigned char>(33 + nl + (nl % 2 == 0 ? 1 : 0));
    put32(dir + 2, 19);
    put32(dir + 10, static_cast<std::uint32_t>(cnf.size()));
    dir[32] = static_cast<unsigned char>(nl);
    std::memcpy(dir + 33, fname, nl);
    std::memcpy(&img[19 * 2048], cnf.data(), cnf.size());
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(img.data()), static_cast<std::streamsize>(img.size()));
    return path;
}

}  // namespace

TEST("PS2 disc: the serial and video mode come from SYSTEM.CNF") {
    const auto iso = makeIso("zen1-ps2-test.iso", "BOOT2 = cdrom0:\\SLES_541.61;1\r\nVER = 1.01\r\nVMODE = PAL\r\n");
    std::string err;
    const auto d = readDisc(iso, &err);
    CHECK(d.has_value());
    if (!d) return;
    CHECK(d->serial == "SLES-54161");
    CHECK(d->bootFile == "SLES_541.61");
    CHECK(d->videoMode == "PAL");
    CHECK(d->volumeId == "TESTDISC");
    CHECK(findKnownDisc("SLES-54161") != nullptr);
    std::filesystem::remove(iso);
}

TEST("PS2 disc: a disc without BOOT2 (PlayStation 1) and a non-ISO file are refused with a reason") {
    const auto ps1 = makeIso("zen1-ps1-test.iso", "BOOT = cdrom:\\SLUS_000.01;1\r\n");
    std::string err;
    CHECK(!readDisc(ps1, &err).has_value());
    CHECK(err.find("BOOT2") != std::string::npos);
    std::filesystem::remove(ps1);
    const auto junk = std::filesystem::temp_directory_path() / "zen1-junk.iso";
    std::ofstream(junk) << "not a disc";
    err.clear();
    CHECK(!readDisc(junk, &err).has_value());
    CHECK(!err.empty());
    std::filesystem::remove(junk);
}

TEST("PS2 pad: each button presses its own PS2 button at once; the joystick drives D-pad and left stick") {
    Translator t(defaultProfileFor("SLES-54161"));
    auto s = t.step(press({1}));
    CHECK(s[Pad::Square]);
    s = t.step({});
    s = t.step(press({4}));
    CHECK(s[Pad::Cross]);
    s = t.step(press({5}));  // released 4, pressed 5
    CHECK(s[Pad::Circle] && !s[Pad::Cross]);
    emu::PlayerInput dir;
    dir.up = dir.left = true;
    s = t.step(dir);
    CHECK(s.up && s.left && !s.down && !s.right);
    CHECK(s.lx == 0x00 && s.ly == 0x00);  // diagonal: both axes
    dir = {};
    dir.right = true;
    s = t.step(dir);
    CHECK(s.right && s.lx == 0xff && s.ly == 0x80);
    s = t.step({});
    CHECK(s.lx == 0x80 && s.ly == 0x80);
}

TEST("PS2 pad: Super Dragon Ball Z keeps its own Square + Triangle throw (buttons 1+2 press both)") {
    Translator t(defaultProfileFor("SLES-54161"));
    const auto s = t.step(press({1, 2}));
    CHECK(s[Pad::Square] && s[Pad::Triangle]);
    CHECK(!s[Pad::L1] && !s[Pad::L2]);
}

TEST("PS2 pad: a combination (3+6 = L2) presses only L2, with no stray single press") {
    Translator t(defaultProfileFor("SLES-54161"));
    // Button 3 first, button 6 two frames later: inside the 3-frame window.
    auto s = t.step(press({3}));
    CHECK(!s[Pad::R1]);
    s = t.step(press({3}));
    CHECK(!s[Pad::R1]);
    s = t.step(press({3, 6}));
    CHECK(s[Pad::L2] && !s[Pad::R1] && !s[Pad::R2]);
    s = t.step(press({3, 6}));
    CHECK(s[Pad::L2]);
    // Let go of 6: button 3 does not turn into a dash attack.
    s = t.step(press({3}));
    CHECK(!s[Pad::L2] && !s[Pad::R1]);
    s = t.step({});
    s = t.step(press({3}));
    CHECK(!s[Pad::R1]);  // waiting for a partner
    s = t.step(press({3}));
    s = t.step(press({3}));
    s = t.step(press({3}));
    CHECK(s[Pad::R1]);  // alone after the window: light dash attack
    s = t.step(press({3, 6}));
    CHECK(s[Pad::R1] && s[Pad::R2] && !s[Pad::L2]);  // too late to combine
}

TEST("PS2 pad: buttons in no combination are never delayed; window 0 still combines same-frame presses") {
    Profile p = defaultProfileFor("SLES-54161");
    Translator t(p);
    CHECK(t.step(press({4}))[Pad::Cross]);  // 4 is in no combination
    p.comboWindow = 0;
    Translator z(p);
    auto s = z.step(press({3}));
    CHECK(s[Pad::R1]);
    s = z.step({});
    s = z.step(press({3, 6}));
    CHECK(s[Pad::L2] && !s[Pad::R1]);
}

TEST("PS2 pad: Start is the player button and Select is the coin button") {
    Translator t;
    emu::PlayerInput in;
    in.start = true;
    in.coin = true;
    const auto s = t.step(in);
    CHECK(s[Pad::Start] && s[Pad::Select]);
}

TEST("PS2 profile: per-game settings change buttons and combinations, separately for P1 and P2") {
    Settings s;
    CHECK(s.parse("[ps2]\ncombo_window = 2\nb6 = \"l2\"\ncombos = \"b1+b4=l1\"\np2_b1 = \"cross\"\np2_combos = \"\"\n"));
    Profile p1 = defaultProfileFor("SLES-54161"), p2 = p1;
    std::vector<std::string> problems;
    applySettings(p1, s, 0, &problems);
    applySettings(p2, s, 1, &problems);
    CHECK(problems.empty());
    CHECK(p1.button[5] == Pad::L2 && p2.button[5] == Pad::L2);  // ps2.b6 is for both players
    CHECK(p1.button[0] == Pad::Square && p2.button[0] == Pad::Cross);
    CHECK(p1.combos.size() == 1 && p1.combos[0].output == Pad::L1);
    CHECK(p2.combos.empty());
    CHECK(p1.comboWindow == 2);
    CHECK(combosToString(p1.combos) == "b1+b4=l1");
    Settings bad;
    CHECK(bad.parse("[ps2]\np1_b1 = \"turbo\"\np1_combos = \"b1+b1=l1\"\n"));
    Profile p = defaultProfile();
    problems.clear();
    applySettings(p, bad, 0, &problems);
    CHECK(problems.size() == 2);
    CHECK(p == defaultProfile());  // nothing half-applied
}

TEST("PS2 disc (real file, optional): Super Dragon Ball Z (Europe) is SLES-54161, PAL") {
    const char* iso = std::getenv("ZEN1_PS2_ISO");
    if (!iso) return;
    std::string err;
    const auto d = readDisc(iso, &err);
    CHECK(d.has_value());
    if (!d) return;
    CHECK(d->serial == "SLES-54161");
    CHECK(d->videoMode == "PAL");
}

TEST("PS2 library (real file, optional): the ISO is listed as a ready PlayStation 2 game with its serial") {
    const char* iso = std::getenv("ZEN1_PS2_ISO");
    if (!iso) return;
    const auto dir = std::filesystem::temp_directory_path() / "zen1-ps2-lib";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir / "PS2");
    std::filesystem::create_symlink(std::filesystem::absolute(iso), dir / "PS2" / std::filesystem::path(iso).filename());
    const std::string j = engine::scanJson(dir);
    CHECK(j.find("\"console\":\"ps2\"") != std::string::npos);
    CHECK(j.find("\"serial\":\"SLES-54161\"") != std::string::npos);
    CHECK(j.find("\"title\":\"Super Dragon Ball Z\"") != std::string::npos);
#ifdef ZEN1_HAVE_SYS256
    CHECK(j.find("\"status\":\"ready\"") != std::string::npos);
#else
    CHECK(j.find("\"status\":\"unsupported\"") != std::string::npos);
#endif
    std::filesystem::remove_all(dir);
}

#ifdef ZEN1_HAVE_SYS256
TEST("PS2 (real file, optional): Super Dragon Ball Z boots on the built-in core at 50 Hz, with save states") {
    // ZEN1_PS2_ISO: the user's Super Dragon Ball Z (Europe) image. Needs EGL + OpenGL ES 3.
    const char* iso = std::getenv("ZEN1_PS2_ISO");
    if (!iso) return;
    const auto saves = std::filesystem::temp_directory_path() / "zen1-ps2-saves";
    std::filesystem::remove_all(saves);
    consoles::setDataDirs(saves, saves / "bios");
    consoles::registerRom("ps2-test", iso);
    consoles::setPs2Pads({defaultProfileFor("SLES-54161"), defaultProfileFor("SLES-54161")});
    std::string err;
    auto m = consoles::create("ps2-test", &err);
    CHECK(m != nullptr);
    if (!m) return;
    CHECK(m->video().refreshHz == 50.0);  // the disc says PAL
    std::vector<std::int16_t> audio;
    for (int f = 1; f <= 1500; ++f) {
        m->runFrame();
        m->takeAudio(audio);
    }
    long lit = 0;
    const auto v = m->video();
    for (int i = 0; i < v.width * v.height; ++i) lit += (m->frame()[i] & 0xffffff) > 0x101010;
    CHECK(lit > 10000);  // the game's own display-mode screen is up by 30 s
    const double seconds = static_cast<double>(audio.size()) / 2.0 / 44100.0;
    CHECK(std::fabs(seconds - 1500.0 / 50.0) < 0.5);  // one runFrame() = one PAL frame
    CHECK(std::filesystem::is_directory(saves / "PS2" / "MemoryCards" / "mc0"));
    const auto state = m->saveState();
    CHECK(state.size() > 1000000);
    CHECK(m->loadState(state));
    m->runFrame();
    std::filesystem::remove_all(saves);
}
#endif

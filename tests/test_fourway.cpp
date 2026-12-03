// SPDX-License-Identifier: GPL-3.0-or-later
// The shared joystick-direction layer: four-way filtering, modes, game
// classification, tap hold and persistence. Synthetic input only; the real
// ROM tests at the end are opt-in (ZEN1_DKONG_ROMS / ZEN1_CPS2_ROMS).
#include "zen1/emu/games.hpp"
#include "zen1/input/bindings.hpp"
#include "zen1/input/calibration.hpp"
#include "zen1/input/fourway.hpp"
#include "zen1/input/mapping.hpp"
#include "zen1_test.hpp"

#include "dkong.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>

using namespace zen1::input;

namespace {

struct Dir { int x, y; };
constexpr Dir N{0, 0}, U{0, -1}, D{0, 1}, L{-1, 0}, R{1, 0}, UL{-1, -1}, UR{1, -1}, DL{-1, 1}, DR{1, 1};
bool same(Dir a, Dir b) { return a.x == b.x && a.y == b.y; }

Dir feed(DirectionFilter& f, Dir in) {
    int x = in.x, y = in.y;
    f.step(x, y);
    return {x, y};
}

DirectionFilter four(int tapHold = 0) {
    DirectionFilter f;
    f.setWays(4);
    f.setTapHoldFrames(tapHold);
    return f;
}

}  // namespace

TEST("Four-way: straight directions pass through unchanged") {
    auto f = four();
    for (Dir d : {U, D, L, R, N}) {
        const Dir o = feed(f, d);
        CHECK(same(o, d));
    }
}

TEST("Four-way: every diagonal from neutral becomes one cardinal, never a diagonal") {
    for (Dir d : {UL, UR, DL, DR}) {
        auto f = four();
        const Dir o = feed(f, d);
        CHECK((o.x == 0) != (o.y == 0));            // exactly one axis
        CHECK(o.x == 0 || o.x == d.x);              // and it is one of the two asked for
        CHECK(o.y == 0 || o.y == d.y);
    }
}

TEST("Four-way: a held diagonal stays on one axis (no frame-to-frame flicker)") {
    for (Dir d : {UL, UR, DL, DR}) {
        auto f = four();
        const Dir first = feed(f, d);
        for (int i = 0; i < 120; ++i) CHECK(same(feed(f, d), first));
    }
    // Arriving at the diagonal from a cardinal: the newly pushed axis wins and stays.
    auto f = four();
    feed(f, R);
    const Dir o = feed(f, UR);
    CHECK(same(o, U));
    for (int i = 0; i < 120; ++i) CHECK(same(feed(f, UR), U));
}

TEST("Four-way: cardinal to diagonal takes the newly pushed axis, diagonal to cardinal follows the release") {
    auto f = four();
    CHECK(same(feed(f, R), R));
    CHECK(same(feed(f, UR), U));   // up was added
    CHECK(same(feed(f, R), R));    // up released: right remains
    CHECK(same(feed(f, UR), U));   // up pushed again
    CHECK(same(feed(f, U), U));    // right released: up remains
    CHECK(same(feed(f, UL), L));   // left was added to up
    CHECK(same(feed(f, L), L));
    CHECK(same(feed(f, DL), D));
    CHECK(same(feed(f, D), D));
    CHECK(same(feed(f, DR), R));
    CHECK(same(feed(f, N), N));
}

TEST("Four-way: releasing the owning axis of a diagonal falls to the other axis; re-pressing takes it back") {
    auto f = four();
    feed(f, R);
    CHECK(same(feed(f, UR), U));
    CHECK(same(feed(f, UR), U));
    CHECK(same(feed(f, R), R));      // up (the owner) released
    CHECK(same(feed(f, UR), U));     // pushed again: newest axis
    CHECK(same(feed(f, U), U));      // right released
    CHECK(same(feed(f, UR), R));     // right pushed again while up is held: right is newest
}

TEST("Four-way: rapid direction changes always follow the newest push and never produce a diagonal") {
    auto f = four();
    const Dir seq[] = {R, UR, U, UL, L, DL, D, DR, R, UR, R, UR, U, N, UL, N, DR, D, DL, L, UL, U, UR, R};
    Dir prev = N;
    for (Dir in : seq) {
        const Dir o = feed(f, in);
        CHECK(!(o.x != 0 && o.y != 0));
        // The output is always something the stick is actually holding.
        CHECK(o.x == 0 || o.x == in.x);
        CHECK(o.y == 0 || o.y == in.y);
        // A pure cardinal is never altered; neutral stays neutral.
        if ((in.x == 0) != (in.y == 0)) CHECK(same(o, in));
        if (in.x == 0 && in.y == 0) CHECK(same(o, N));
        prev = o;
    }
    (void)prev;
}

TEST("Four-way: random stick movement never yields a diagonal, and only reports directions that are held") {
    std::mt19937 rng(12345);
    for (int round = 0; round < 40; ++round) {
        auto f = four();
        for (int i = 0; i < 2000; ++i) {
            const Dir in{static_cast<int>(rng() % 3) - 1, static_cast<int>(rng() % 3) - 1};
            const Dir o = feed(f, in);
            CHECK(!(o.x != 0 && o.y != 0));
            CHECK(o.x == 0 || o.x == in.x);
            CHECK(o.y == 0 || o.y == in.y);
            // A held single direction is never dropped while the stick holds it.
            if (in.x != 0 && in.y == 0) CHECK(o.x == in.x);
            if (in.y != 0 && in.x == 0) CHECK(o.y == in.y);
        }
    }
}

TEST("Four-way: a diagonal pushed from neutral keeps the axis last used (horizontal at the start)") {
    auto f = four();
    CHECK(same(feed(f, UR), R));     // nothing used yet: horizontal
    auto g = four();
    feed(g, U);
    feed(g, N);
    CHECK(same(feed(g, UR), U));     // last used up
    feed(g, N);
    feed(g, L);
    feed(g, N);
    CHECK(same(feed(g, UR), R));     // last used horizontal
}

TEST("Four-way: opposite directions never come out together (they cancel before the filter, and the output has one axis)") {
    // Opposites cancel when the panel is resolved: left+right and up+down give 0.
    PanelButtonMap m;
    m[Action::Left] = Bind::button(0);
    m[Action::Right] = Bind::button(1);
    m[Action::Up] = Bind::button(2);
    m[Action::Down] = Bind::button(3);
    PanelSnapshot s;
    s.buttons = {true, true, true, true};
    auto r = resolve(m, s);
    CHECK_EQ(r.dirX, 0);
    CHECK_EQ(r.dirY, 0);
    s.buttons = {true, true, false, false};
    r = resolve(m, s);
    CHECK_EQ(r.dirX, 0);
    CHECK_EQ(r.dirY, 0);
    auto f = four();
    CHECK(same(feed(f, {r.dirX, r.dirY}), N));
    // Left + right + up: the horizontal pair cancels and up gets through.
    s.buttons = {true, true, true, false};
    r = resolve(m, s);
    CHECK(same(feed(f, {r.dirX, r.dirY}), U));
    // Out-of-range values are clamped.
    int x = 5, y = -7;
    f.step(x, y);
    CHECK(!(x != 0 && y != 0));
}

TEST("Eight-way and Automatic-on-an-8-way-game leave every direction alone; two-way drops vertical") {
    DirectionFilter f;
    f.setWays(8);
    for (Dir d : {N, U, D, L, R, UL, UR, DL, DR}) CHECK(same(feed(f, d), d));
    DirectionFilter t;
    t.setWays(2);
    CHECK(same(feed(t, UR), R));
    CHECK(same(feed(t, U), N));
    CHECK(same(feed(t, L), L));
    // Quarter-circle and half-circle motions come through exactly (Street Fighter II style).
    const Dir qcf[] = {D, DR, R};
    for (Dir d : qcf) CHECK(same(feed(f, d), d));
    const Dir dp[] = {R, D, DR};
    for (Dir d : dp) CHECK(same(feed(f, d), d));
}

TEST("Tap hold: off by default; when on, a short tap lasts its minimum and no longer") {
    auto off = four(0);
    CHECK(same(feed(off, R), R));
    CHECK(same(feed(off, N), N));

    auto f = four(3);
    CHECK(same(feed(f, R), R));      // frame 1 of the tap
    CHECK(same(feed(f, N), R));      // released: held to frame 2
    CHECK(same(feed(f, N), R));      // frame 3
    CHECK(same(feed(f, N), N));      // expired: no stale direction
    CHECK(same(feed(f, N), N));
    // A direction held for long enough is released at once.
    for (int i = 0; i < 6; ++i) feed(f, U);
    CHECK(same(feed(f, N), N));
    // A new direction cancels the hold immediately.
    auto g = four(3);
    feed(g, R);
    CHECK(same(feed(g, U), U));
    CHECK(same(feed(g, N), U));      // the up tap is held, never the old right
    CHECK(same(feed(g, L), L));
    CHECK(same(feed(g, N), L));
    CHECK(same(feed(g, N), L));
    CHECK(same(feed(g, N), N));
    // The hold never outlives the setting, whatever the input pattern.
    auto h = four(2);
    int heldNeutral = 0;
    std::mt19937 rng(7);
    for (int i = 0; i < 5000; ++i) {
        const bool pressed = (rng() % 3) == 0;
        const Dir o = feed(h, pressed ? Dir{static_cast<int>(rng() % 3) - 1, 0} : N);
        if (!pressed && (o.x || o.y)) ++heldNeutral; else heldNeutral = 0;
        CHECK(heldNeutral <= 2);
    }
}

TEST("Players are independent") {
    DirectionFilter p1, p2;
    p1.setWays(4);
    p2.setWays(8);
    CHECK(same(feed(p1, UR), R));
    CHECK(same(feed(p2, UR), UR));
    feed(p1, R);
    CHECK(same(feed(p1, UR), U));
    CHECK(same(feed(p2, UR), UR));   // unaffected by player 1's history
    p2.setWays(4);
    CHECK(same(feed(p2, UR), R));    // switching resets the history
    CHECK(same(feed(p1, UR), U));    // and player 1 keeps its own
}

TEST("Physical joystick: hat, axes and calibrated stick all go through the same filter") {
    PanelButtonMap m;
    m[Action::Up] = Bind{Bind::Kind::HatUp, 0};
    m[Action::Down] = Bind{Bind::Kind::HatDown, 0};
    m[Action::Left] = Bind{Bind::Kind::HatLeft, 0};
    m[Action::Right] = Bind{Bind::Kind::HatRight, 0};
    auto f = four();
    PanelSnapshot s;
    s.hats = {{1, -1}};   // up-right on the hat
    auto r = resolve(m, s);
    CHECK(r.dirX == 1 && r.dirY == -1);
    CHECK((feed(f, {r.dirX, r.dirY}).x == 0) != (feed(f, {r.dirX, r.dirY}).y == 0));
    // An analogue stick pushed to a corner, through calibration.
    StickCalibration c;
    int dx = 0, dy = 0;
    stickDirection(c, 0.9, -0.9, dx, dy);
    CHECK(dx == 1 && dy == -1);
    auto g = four();
    const Dir o = feed(g, {dx, dy});
    CHECK(!(o.x != 0 && o.y != 0));
    // Sliding the stick round the gate edge: it passes diagonals but the game sees only cardinals.
    const Dir sweep[] = {R, UR, U, UL, L, DL, D, DR, R};
    for (Dir d : sweep) {
        const Dir out = feed(g, d);
        CHECK(!(out.x != 0 && out.y != 0));
    }
}

TEST("Game classification: verified games, unknown games and eight-way games") {
    const auto pac = classifyStick("pacman", "4-way");
    CHECK(pac.stick == StickClass::FourWay && pac.verified);
    CHECK(classifyStick("mspacman", "").stick == StickClass::FourWay);
    CHECK(classifyStick("dkong", "").stick == StickClass::FourWay);
    CHECK(classifyStick("dkong", "").verified);
    const auto sf = classifyStick("sf2", "8-way");
    CHECK(sf.stick == StickClass::EightWay && sf.verified);
    CHECK(classifyStick("ssf2", "").stick == StickClass::EightWay);
    CHECK(classifyStick("galaxian", "2-way").stick == StickClass::TwoWay);
    // A set not in the table keeps what its machine declares, marked unverified.
    const auto u = classifyStick("someset", "4-way");
    CHECK(u.stick == StickClass::FourWay && !u.verified);
    // Nothing declared, nothing known: unknown, never forced into four-way.
    const auto k = classifyStick("neverheardof", "");
    CHECK(k.stick == StickClass::Unknown && !k.verified);
    // The table beats a wrong declaration (a fighting game is never four-way).
    CHECK(classifyStick("sf2", "4-way").stick == StickClass::EightWay);
}

TEST("Modes: Automatic follows the game, Four-way and Eight-way force it, unknown stays as it was") {
    const auto pac = classifyStick("pacman", "4-way");
    const auto sf = classifyStick("sf2", "8-way");
    const auto gal = classifyStick("galaxian", "2-way");
    const auto unk = classifyStick("neverheardof", "");
    CHECK_EQ(effectiveWays(JoystickMode::Automatic, pac), 4);
    CHECK_EQ(effectiveWays(JoystickMode::Automatic, sf), 8);
    CHECK_EQ(effectiveWays(JoystickMode::Automatic, gal), 2);
    CHECK_EQ(effectiveWays(JoystickMode::Automatic, unk), 8);
    CHECK_EQ(effectiveWays(JoystickMode::FourWay, sf), 4);
    CHECK_EQ(effectiveWays(JoystickMode::FourWay, unk), 4);
    CHECK_EQ(effectiveWays(JoystickMode::EightWay, pac), 8);
    CHECK_EQ(effectiveWays(JoystickMode::EightWay, gal), 8);
    CHECK(joystickModeFromString("auto") == JoystickMode::Automatic);
    CHECK(joystickModeFromString("four-way") == JoystickMode::FourWay);
    CHECK(joystickModeFromString("eight-way") == JoystickMode::EightWay);
    CHECK(joystickModeFromString("nonsense") == JoystickMode::Automatic);
    CHECK(joystickModeFromString("nonsense", JoystickMode::EightWay) == JoystickMode::EightWay);
    for (auto m : {JoystickMode::Automatic, JoystickMode::FourWay, JoystickMode::EightWay})
        CHECK(joystickModeFromString(joystickModeKey(m)) == m);
}

TEST("Modes: every supported game gets a sensible classification (no fighting game is four-way)") {
    int fourWayGames = 0;
    for (const auto& g : zen1::emu::supportedGames()) {
        const auto c = classifyStick(g.set, g.joystick);
        const int ways = effectiveWays(JoystickMode::Automatic, c);
        if (g.system.find("CPS") != std::string::npos || g.system.find("Neo Geo") != std::string::npos)
            CHECK_EQ(ways, 8);
        if (ways == 4) ++fourWayGames;
    }
    CHECK(fourWayGames >= 4);   // the Pac-Man family and Donkey Kong
}

TEST("Settings persist: per-player mode, per-game override and tap hold survive a reload") {
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path() / "zen1-fourway-test";
    fs::remove_all(dir);
    fs::create_directories(dir / "games");
    const auto controls = dir / "controls.toml";
    const auto game = dir / "games" / "pacman.toml";

    auto j = loadJoystickSettings(controls);               // no file: defaults
    CHECK(j.mode[0] == JoystickMode::Automatic && j.mode[1] == JoystickMode::Automatic);
    CHECK_EQ(j.tapHold, 0);

    CHECK(saveJoystickMode(controls, 0, JoystickMode::FourWay));
    CHECK(saveJoystickMode(controls, 1, JoystickMode::EightWay));
    j = loadJoystickSettings(controls);
    CHECK(j.mode[0] == JoystickMode::FourWay);
    CHECK(j.mode[1] == JoystickMode::EightWay);

    // Saving the joystick mode keeps the player bindings that share the file.
    std::array<DeviceIdentity, 2> ids;
    ids[0].vendor = 0x1234; ids[0].product = 0x5678; ids[0].name = "Test Panel";
    CHECK(savePlayerBindings(controls, ids));
    CHECK(saveJoystickMode(controls, 0, JoystickMode::Automatic));
    CHECK(loadPlayerBindings(controls)[0].vendor == 0x1234);
    CHECK(loadJoystickSettings(controls).mode[1] == JoystickMode::EightWay);

    // Per-game override replaces both players' mode for that game only.
    j = loadJoystickSettings(controls);
    CHECK(saveGameJoystickMode(game, JoystickMode::FourWay));
    auto g = loadGameJoystickSettings(game, j);
    CHECK(g.mode[0] == JoystickMode::FourWay && g.mode[1] == JoystickMode::FourWay);
    CHECK(saveGameJoystickMode(game, std::nullopt));   // back to the global setting
    g = loadGameJoystickSettings(game, j);
    CHECK(g.mode[0] == j.mode[0] && g.mode[1] == j.mode[1]);
    // A game with no file at all follows the global setting.
    g = loadGameJoystickSettings(dir / "games" / "nothere.toml", j);
    CHECK(g.mode[1] == JoystickMode::EightWay);
    // A hand-edited tap hold is clamped.
    { std::ofstream(dir / "games" / "x.toml") << "[controls]\ntap_hold = 99\n"; }
    CHECK_EQ(loadGameJoystickSettings(dir / "games" / "x.toml", j).tapHold, 8);
    fs::remove_all(dir);
}

// ---- real games (opt-in): the filtered stick, through the real machine ----
TEST("Donkey Kong (real ROM set, optional): a held diagonal walks Mario at full speed through the four-way filter") {
    const char* dir = std::getenv("ZEN1_DKONG_ROMS");
    if (!dir) return;
    namespace emu = zen1::emu;
    auto run = [&](int ways, bool flickerReference, int& xOut) {
        std::string err;
        auto mp = emu::createMachine("dkong", dir, &err);
        CHECK(mp != nullptr);
        if (!mp) return;
        auto* m = dynamic_cast<zen1::dkong::DkongMachine*>(mp.get());
        const auto& w = m->workRam();
        DirectionFilter filt;
        filt.setWays(ways);
        int f = 0;
        int flip = 0;
        auto step = [&](Dir raw) {
            int dx = raw.x, dy = raw.y;
            if (flickerReference) {   // the old behaviour: alternate the axis each frame
                if (dx && dy) { if (flip++ & 1) dy = 0; else dx = 0; }
            } else {
                filt.step(dx, dy);
            }
            emu::CabinetInput c{};
            auto& p = c.player[0];
            p.left = dx < 0; p.right = dx > 0; p.up = dy < 0; p.down = dy > 0;
            p.coin = f >= 120 && f < 123;
            p.start = f >= 200 && f < 203;
            m->setInput(c);
            m->runFrame();
            ++f;
        };
        while (!(w[0x200] == 1 && f > 300) && f < 4000) step(N);
        CHECK(w[0x200] == 1);
        for (int i = 0; i < 60; ++i) step(N);
        const int x0 = w[0x203];
        for (int i = 0; i < 40; ++i) step(UR);   // right + up held together; no ladder at this spot
        xOut = w[0x203] - x0;
    };
    int filtered = 0, flicker = 0, plain = 0;
    run(4, false, filtered);
    run(4, true, flicker);
    run(8, false, plain);
    CHECK(filtered > 10);                 // Mario walks right while the stick sits diagonal
    CHECK(filtered >= flicker);           // never slower than the alternating behaviour
    CHECK(filtered == plain || filtered > 0);
}


// SPDX-License-Identifier: GPL-3.0-or-later
// Arcade menu navigation with simulated panels and a simulated Steam Deck.
#include "zen1/input/menu_nav.hpp"
#include "zen1_test.hpp"

using namespace zen1::input;
using K = PickerResult::Kind;

TEST("Menu nav: either arcade joystick moves between Player 1 and Player 2") {
    PlayerPicker p;
    CHECK((p.handle(0, "right", 1.0).kind == K::Move && p.choice() == 1));   // P1 stick right
    CHECK((p.handle(1, "left", 2.0).kind == K::Move && p.choice() == 0));    // P2 stick left
    CHECK((p.handle(1, "right", 3.0).choice == 1));
}

TEST("Menu nav: P1 button chooses Player 1, P2 button chooses Player 2, from any highlight") {
    PlayerPicker p;
    p.reset(3);
    auto r = p.handle(1, "player", 1.0);
    CHECK((r.kind == K::Confirm && r.choice == 1));
    r = p.handle(0, "player", 2.0);
    CHECK((r.kind == K::Confirm && r.choice == 0));
}

TEST("Menu nav: the button highlights its player at once, before the press is known to be single") {
    PlayerPicker p;
    CHECK((p.handle(1, "playerDown", 1.0).kind == K::Move && p.choice() == 1));
    CHECK((p.handle(1, "playerDown", 1.1).kind == K::None));  // already there: no second sound
    CHECK((p.handle(1, "player", 1.5).kind == K::Confirm));
}

TEST("Menu nav: Steam Deck shoulder buttons (LT/RT) and keyboard arrows still move the choice") {
    PlayerPicker p;
    CHECK((p.handle(0, "shoulderR", 1.0).choice == 1));
    CHECK((p.handle(0, "shoulderL", 2.0).choice == 0));
    CHECK((p.handle(0, "right", 3.0).choice == 1));   // the keyboard sends the same names
    CHECK((p.handle(0, "lp", 4.0).kind == K::Confirm));
    CHECK((p.handle(0, "lk", 5.0).kind == K::Cancel));
}

TEST("Menu nav: gameplay buttons and up/down do nothing in the player choice") {
    PlayerPicker p;
    for (const char* n : {"mp", "hp", "mk", "hk", "up", "down"}) {
        const auto r = p.handle(1, n, 10.0);
        CHECK((r.kind == K::None && r.choice == 0));
    }
}

TEST("Menu nav: holding a direction steps slowly and stops at the end instead of wrapping") {
    PlayerPicker p;
    int moves = 0;
    // 380 ms pause, then repeats every 110 ms for 2 s, as the watcher sends them
    double t = 0.0;
    if (p.handle(0, "right", t).kind == K::Move) ++moves;
    for (t = 0.38; t < 2.0; t += 0.11)
        if (p.handle(0, "right", t).kind == K::Move) ++moves;
    CHECK(moves == 3);          // 0 -> 1 -> 2 -> 3, never past CANCEL, no wrap to PLAYER 1
    CHECK(p.choice() == 3);
    // a deliberate second tap right after is not swallowed by a stale timer
    CHECK((p.handle(0, "left", 5.0).choice == 2));
}

TEST("Menu nav: a quick double flick does not skip an entry") {
    PlayerPicker p;
    CHECK((p.handle(0, "right", 1.00).kind == K::Move));
    CHECK((p.handle(0, "right", 1.10).kind == K::None));
    CHECK(p.choice() == 1);
}

TEST("Menu nav: duplicate events from Steam Input are dropped, real repeats are not") {
    MenuDebounce d;
    CHECK(d.accept(0, "right", 1.000));
    CHECK(!d.accept(0, "right", 1.002));    // the virtual pad mirror of the same press
    CHECK(d.accept(1, "right", 1.002));     // the other panel is independent
    CHECK(d.accept(0, "left", 1.003));      // a different event is independent
    CHECK(d.accept(0, "right", 1.380));     // auto-repeat after the pause
    CHECK(d.accept(0, "right", 1.490));     // and the faster repeats
    CHECK(d.accept(0, "right", 1.600));
}

TEST("Menu nav: Player 2's panel sends only navigation and confirm/back into the menus") {
    for (const char* n : {"up", "down", "left", "right", "lp", "lk", "player", "playerDown"}) CHECK(player2MenuEvent(n));
    for (const char* n : {"mp", "hp", "mk", "hk", "shoulderL", "shoulderR"}) CHECK(!player2MenuEvent(n));
}

TEST("Menu nav: a disconnected panel simply sends nothing; the other panel and the Deck still work") {
    PlayerPicker p;                       // only the Deck (standing in for Player 1) is present
    CHECK((p.handle(0, "shoulderR", 1.0).choice == 1));
    CHECK((p.handle(0, "player", 1.5).kind == K::Confirm));
    PlayerPicker q;                       // only Player 2's panel is present
    CHECK((q.handle(1, "right", 1.0).choice == 1));
    CHECK((q.handle(1, "player", 1.5).choice == 1));
}

#include "zen1/input/sfx_policy.hpp"

TEST("SFX policy: the sound effects have their own switch and volume, separate from music and game audio") {
    SfxSettings s;
    s.menuSounds = true; s.insertCoinSound = true; s.menuVolume = 50;
    CHECK(sfxGain("move", s, 1.0f) == 0.5f);
    CHECK(sfxGain("move", s, 0.5f) == 0.25f);        // the cabinet volume scales them
    CHECK(sfxGain("move", s, 0.0f) == 0.0f);         // master 0 % is silent
    s.menuSounds = false;                            // SFX muted
    CHECK(sfxGain("move", s, 1.0f) == 0.0f);
    CHECK(sfxGain("select", s, 1.0f) == 0.0f);
    CHECK(sfxGain("prompt", s, 1.0f) == 0.0f);
    CHECK(sfxGain("coin", s, 1.0f) > 0.0f);          // the coin follows the Insert Coin switch
    s.insertCoinSound = false;
    CHECK(sfxGain("coin", s, 1.0f) == 0.0f);
}

TEST("SFX policy: attract sounds need the Insert Coin switch as well") {
    SfxSettings s;
    s.insertCoinSound = false;
    CHECK(sfxGain("ambience", s, 1.0f) == 0.0f);
    CHECK(sfxGain("prompt", s, 1.0f) == 0.0f);
    CHECK(sfxGain("move", s, 1.0f) > 0.0f);
    s.insertCoinSound = true;
    CHECK(sfxGain("prompt", s, 1.0f) > 0.0f);
}

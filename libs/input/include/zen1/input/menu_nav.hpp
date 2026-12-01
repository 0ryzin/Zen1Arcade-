// SPDX-License-Identifier: GPL-3.0-or-later
//
// Menu navigation rules that do not depend on Qt, so they can be tested with
// simulated panels and a simulated Steam Deck:
//
//  * MenuDebounce drops the same event from the same player arriving twice in
//    a few milliseconds. That is what Steam Input produces when it mirrors one
//    physical press as a virtual pad as well, or when two Deck devices are
//    open. Auto-repeat from a held direction is far slower than the window, so
//    it passes untouched.
//  * PlayerPicker is the Player 1 / Player 2 / Both / Cancel choice. Either
//    arcade joystick (left/right) or the Deck's shoulder buttons move it, a
//    player's own dedicated button chooses that player, and the six gameplay
//    buttons do nothing here (only LP confirms and LK cancels, the menus'
//    standing convention).
#pragma once

#include <array>
#include <map>
#include <string>

namespace zen1::input {

class MenuDebounce {
public:
    explicit MenuDebounce(double windowSeconds = 0.035) : window_(windowSeconds) {}
    // True when the event should be delivered.
    bool accept(int player, const std::string& name, double nowSeconds) {
        auto& last = last_[static_cast<size_t>(player == 1 ? 1 : 0)][name];
        const bool seen = last != 0.0;
        const bool ok = !seen || nowSeconds - last >= window_ || nowSeconds < last;
        if (ok) last = nowSeconds > 0.0 ? nowSeconds : 1e-9;
        return ok;
    }
    void reset() { last_ = {}; }

private:
    double window_;
    std::array<std::map<std::string, double>, 2> last_;
};

struct PickerResult {
    enum class Kind { None, Move, Confirm, Cancel };
    Kind kind = Kind::None;
    int choice = 0;  // the highlighted entry after the event (0 P1, 1 P2, 2 BOTH, 3 CANCEL)
};

class PlayerPicker {
public:
    static constexpr int kCount = 4;
    // A held direction repeats about every 110 ms after a 380 ms pause; the
    // picker takes a step at most this often, so holding walks along the
    // entries instead of racing across them.
    static constexpr double kMinStep = 0.25;

    int choice() const { return choice_; }
    void reset(int choice = 0) {
        choice_ = choice < 0 ? 0 : choice >= kCount ? kCount - 1 : choice;
        lastStep_ = -1e9;
    }

    // `fromPlayer`: 0 = Player 1's panel (or the Deck, which stands in for it),
    // 1 = Player 2's panel. `name` is the menu event name.
    PickerResult handle(int fromPlayer, const std::string& name, double nowSeconds) {
        const int p = fromPlayer == 1 ? 1 : 0;
        if (name == "left" || name == "shoulderL") return step(-1, nowSeconds);
        if (name == "right" || name == "shoulderR") return step(1, nowSeconds);
        if (name == "playerDown") {  // the button went down: show the choice at once
            const bool changed = choice_ != p;
            choice_ = p;
            return {changed ? PickerResult::Kind::Move : PickerResult::Kind::None, choice_};
        }
        if (name == "player") {      // the press was a single press: it is that player's choice
            choice_ = p;
            return {PickerResult::Kind::Confirm, choice_};
        }
        if (name == "lp") return {PickerResult::Kind::Confirm, choice_};
        if (name == "lk") return {PickerResult::Kind::Cancel, choice_};
        return {PickerResult::Kind::None, choice_};  // up/down and gameplay buttons: nothing
    }

private:
    PickerResult step(int d, double now) {
        if (now - lastStep_ < kMinStep) return {PickerResult::Kind::None, choice_};
        const int next = choice_ + d;
        if (next < 0 || next >= kCount) return {PickerResult::Kind::None, choice_};  // stops at the ends
        choice_ = next;
        lastStep_ = now;
        return {PickerResult::Kind::Move, choice_};
    }
    int choice_ = 0;
    double lastStep_ = -1e9;
};

// Which events the Player 2 panel may send into the menus: moving about and
// the confirm/back/player buttons. Its other gameplay buttons stay silent.
inline bool player2MenuEvent(const std::string& name) {
    return name == "up" || name == "down" || name == "left" || name == "right" || name == "lp" || name == "lk" ||
           name == "player" || name == "playerDown";
}

}  // namespace zen1::input

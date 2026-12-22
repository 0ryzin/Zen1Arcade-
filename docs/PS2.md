# PlayStation 2 in Zen1

PlayStation 2 disc images run inside Zen1's engine on **Play!**'s PS2 core (Jean-Philip
Desjardins, BSD-2-Clause), the same core Zen1 already uses for Namco System 256. No
other emulator is started; there is no separate window or frontend. The core comes with
Zen1 builds made with `ZEN1_WITH_SYS256=ON` (the Linux release builds). Builds without it
list PS2 discs with the reason they cannot run.

## Status

| Game | Disc | Status | Evidence |
|---|---|---|---|
| Super Dragon Ball Z | SLES-54161 (Europe, PAL) | **Experimental: plays in scripted runs** | Boots with no BIOS file; display-mode, auto-save and health screens; logos, title, intro movie; main menu, Original mode, character select, world map; a battle against Vegeta runs (timer, hits, combo counter, ki blasts, flight), driven only by cabinet stick and buttons. Picture checked in screenshots, sound levels and speed measured. Mesa software rendering, not a GPU, not the Steam Deck, not played by a person. |

No other PS2 disc has been tried. A disc that boots on Play! is likely to boot here; Play!'s
own compatibility list is the best guide, and many games will not work.

## Files

- Put the disc image (`.iso`) anywhere in `Games`. Zen1 reads its `SYSTEM.CNF` to check it
  is a PS2 disc and to find its serial (e.g. SLES-54161); a PlayStation 1 disc or any other
  `.iso` is listed as unsupported with the reason. Nothing in the image is changed.
- **No BIOS file is needed**: Play! has its own built-in replacement for the PS2 BIOS.
- Memory cards (two slots) are folders in `Saves/PS2/MemoryCards/mc0` and `mc1`, shared by
  all PS2 games like a real console's cards. Play!'s own settings are in `Saves/PS2`.
- Save states: the usual Zen1 keys (F5 save / F9 load), `SaveStates/<set>.state`.

## Speed

The game's frames are paced by Zen1 at the rate the emulated video chip runs at, also when the game changes it. For a
PAL game that offers a 60 Hz mode (Super Dragon Ball Z's first screen does), choose **PAL 60** on a 60 Hz screen such as
the cabinet's: one game frame per refresh is smoother than 50 frames spread over 60. PAL 50 is a little lighter on the CPU.

Rendering is OpenGL ES 3.2 through EGL, using the system's own graphics driver (the
Steam Deck's on the Deck). With software rendering on 2 CPU cores, menus run faster than
real time and battles at about 25-35 frames a second, so a GPU is needed for full speed.

## Controls

The cabinet stick drives **both the D-pad and the left analogue stick** (full deflection;
diagonals push both axes), so games that read either work. The player button is
**Start** and the coin button is **Select**. The six buttons:

| | Button 1 (LP) | Button 2 (MP) | Button 3 (HP) |
|---|---|---|---|
| Top row | Square | Triangle | R1 |
| | **Button 4 (LK)** | **Button 5 (MK)** | **Button 6 (HK)** |
| Bottom row | Cross | Circle | R2 |

Pad buttons with no button of their own are reached with **two-button combinations**:
press both within a short window (3 frames by default) and only the combination's button is
pressed, not the two buttons' own. If one of the two is let go, the other presses nothing
until it is let go too, so there is no stray attack. Buttons that are in no combination are
never delayed.

Generic default: buttons 2+5 = L1, buttons 3+6 = L2.

### Super Dragon Ball Z default

| Cabinet | PS2 | In the game |
|---|---|---|
| Button 1 | Square | Light attack |
| Button 2 | Triangle | Heavy attack |
| Button 3 | R1 | Light dash attack |
| Button 4 | Cross | Block |
| Button 5 | Circle | Jump / fly |
| Button 6 | R2 | Heavy dash attack |
| Buttons 1 + 2 | Square + Triangle | Throw (the game's own combination, kept as is) |
| Buttons 3 + 6 | L2 | Dash without attacking |
| Player button | Start | Start / pause |

L1 (also throw) has no combination by default because the game's own Square + Triangle
throw does the same. Every action in the game's list can be reached.

In the scripted test, jumping (Circle) and the dash (3 + 6) were seen on screen, along with
attacks landing. Block, throw and the two dash attacks reach the game as the right PS2
buttons (tests/test_ps2.cpp), but each one's animation has not been checked on screen.

### Changing the layout

Per game and per player, in `Configurations/games/<set>.toml` (the set is shown in the
library, e.g. `ps2-super-dragon-ball-z-europe`):

```toml
[ps2]
b1 = "square"              # both players; b1 ... b6
p2_b4 = "cross"            # one player only (p1_ / p2_), wins over b1 ... b6
combos = "b3+b6=l2"        # both players; "" = no combinations
p1_combos = "b3+b6=l2, b4+b5=l1"
combo_window = 3           # frames, 0-30
```

Pad button names: `cross circle square triangle l1 l2 r1 r2 l3 r3 select start none`.
Which physical button or stick is "button 1" for each player is set as for every other
game (Settings, Controls); the Steam Deck's own controls are never made an arcade player.
Values Zen1 does not understand are ignored and written to the engine log. There is no
on-screen editor for PS2 layouts yet.

## Limits

- Linux only (the core builds on Linux with EGL and OpenGL ES 3.2). No Windows build exists.
- No right analogue stick, L3 or R3 by default (they can be put on a button or combination).
- No vibration, no USB devices, no network or hard-disk games.
- Only PS2 `.iso` images. CHD/CSO for PS2 are not listed yet.

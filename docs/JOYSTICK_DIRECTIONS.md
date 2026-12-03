# Joystick directions: four-way, eight-way, automatic

The cabinet's sticks are eight-way. Many classic games (Pac-Man, Donkey Kong) were built for four-way
sticks and never expect a diagonal. Zen1 turns the cabinet's direction into what the game's own stick
would have sent in one shared place, `libs/input/include/zen1/input/fourway.hpp`
(`DirectionFilter`), used by the engine for every machine and every input source (panel, Steam Deck,
keyboard). No machine filters directions itself.

## Modes

| Mode | Behaviour |
| --- | --- |
| Automatic | Uses the game's known stick: four-way games are filtered, two-way games lose vertical, eight-way and unknown games are left as they are. |
| Four-way | Always filters diagonals to one cardinal direction. |
| Eight-way | Passes every direction through. |

Set per player in **Setup > Controllers > Joysticks** (saved in `Configurations/controls.toml`, `[joystick]`
`player1` / `player2`). A game can override both players in **Setup > Directions for <game>** (saved in
`Configurations/games/<set>.toml`, `[controls] joystick`). The setting is read when a game starts.

## Which axis wins on a diagonal

* A diagonal becomes the axis pushed most recently.
* A held diagonal stays on that axis (no flicker between the two).
* Releasing one axis falls to the other; pushing an axis again takes the stick back.
* A diagonal pushed from neutral keeps the axis last used (horizontal at the very start).
* Left+right and up+down cancel before the filter, so opposite directions never reach the game.

The earlier restriction fed its own output back as the "previous" direction, so a held diagonal
alternated between the two axes every frame. In Donkey Kong that halved Mario's walking speed
(13 px against 27 px in 40 frames with the stick held up-right).

## Tap hold (off by default)

`[joystick] tap_hold = N` (or `[controls] tap_hold = N` for one game, N = 0..8 frames) keeps a direction
that was released after fewer than N frames until it has lasted N frames, so a tap shorter than a game's
input polling is not lost. It never lasts longer than N frames, is cancelled by any new direction and never
applies to a direction held for N frames or more. It is off because the emulator reads the stick on every
frame and no game has been shown to need it; turning it on for a game is a per-game decision.

## Classification

`classifyStick()` looks the set up in a table checked against the original input definitions (MAME
`pacman.cpp` and `dkong.cpp`: `PORT_4WAY`; `galaxian.cpp`: `PORT_2WAY`; the Capcom panels: `PORT_8WAY`).
A set not in the table keeps the stick type its machine module declares and is reported as unverified.
Nothing is guessed from the genre. Verified: the Pac-Man family (pacman, puckman, mspacman) and
Donkey Kong (four-way), the Galaxian sets (two-way), Street Fighter II sets and Super Street Fighter II
(eight-way).

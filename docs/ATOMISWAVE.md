# Sammy Atomiswave (Metal Slug 6)

Status: **Experimental**. Metal Slug 6 is an Atomiswave game (Sega NAOMI-based hardware), not a Neo Geo
game. Zen1 runs it inside its own engine with Flycast's core (GPL-2.0-or-later), built from a pinned
commit as a library (`lib/zen1/flycast_libretro.so`). No other program is started.

## Files

Put both zips in `Games` (any name; they are found by CRC):

- `mslug6.zip`: the MAME set (ax3001p01.fmem1, ax3001m01.mrom1 to ax3004m01.mrom4).
- `awbios.zip`: the Atomiswave BIOS (bios0.ic23, bios1.ic23).

The library says what is missing if either is absent. Saves go in `Saves/HighScores/Atomiswave` (see HIGH_SCORES.md).

## Controls

Cabinet buttons 1 to 4 are Shoot, Jump, Grenade and Switch weapon; coin and start as usual. The
Setup screen's per-game button page works for it like for any arcade game.

## Tested

Scripted runs only (no person, no Steam Deck, no cabinet): boot, logos, Mode and Soldier Select,
Mission 1, continue and game over, with sound. On software OpenGL with 2 CPU cores up to 40% of
gameplay frames were late; a real GPU should be much faster but has not been tried. Menus are in
Japanese (the BIOS's region).

## Building

`-DZEN1_WITH_ATOMISWAVE=ON` (Linux, EGL and OpenGL ES 3 headers) fetches and builds Flycast; or
`-DZEN1_FLYCAST_CORE=/path/flycast_libretro.so` uses an already built one. At run time
`ZEN1_FLYCAST_CORE` overrides where the engine looks.

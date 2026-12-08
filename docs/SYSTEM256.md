# Namco System 256 (Super Dragon Ball Z): research and plan

Status: **experimental, in Zen1's engine (Linux builds with `ZEN1_WITH_SYS256=ON`, as the release build is).**
Super Dragon Ball Z boots, takes coins, starts and plays full fights inside Zen1. Not yet checked at full speed on
a real GPU, not played by a person.

## In Zen1 (machines/sys256)

* `sys256_module.cpp`: the game list entry. The set is the dongle zip (found by its CRCs, any file name, anywhere
  in `Games`) plus the DVD image `db1.chd`, looked for in `<zip folder>/superdbz/`, then next to the zip, then
  anywhere in `Games`; its CHD header SHA1 must be MAME's. `sys256.zip` (the boot ROM) is not needed: Play!'s
  core boots the game with its own high-level BIOS. Missing files are listed in the library as for other sets.
* `core/sys256_core.cpp` (built inside Play!'s CMake project): the machine.
  * **Timing:** Play!'s core runs on its own thread and stops at every vertical blank until Zen1 asks for the
    next frame, so one `runFrame()` is one emulated frame (checked: 600 frames give exactly 10.0 s of audio) and
    Zen1's pacing, pause and frame skipping apply. A frame the core cannot finish in 200 ms shows the previous
    picture rather than freezing Zen1.
  * **Video:** Play!'s OpenGL ES GS renderer on an offscreen EGL surface (Mesa's surfaceless platform first,
    then the default display), 640 x 480, read back after every flip.
  * **Audio:** the SPU2 output, 44.1 kHz stereo, into Zen1's mixer.
  * **Input:** the cabinet's players 1 and 2 are JVS players 1 and 2: stick, Start, buttons 1-4 (JVS push
    buttons 1-4). Coins go to the JVS coin counter (one shared chute); the service button is the JVS service
    switch.
  * Play!'s settings file is kept in `Saves/System256/`.
* `CMakeLists.txt`: fetches Play! at the pinned commit, applies `tools/sys256/play-zen1.patch`, builds it as its
  own project and merges it into one object whose only global symbols are `zen1::sys256::*`.
* Builds without the option keep listing the game as not supported, with the reason.

### Tested with the user's files, in Zen1 (scripted, headless, Mesa software GL, 2 CPU cores)

Japan-only notice, Crafts & Meister and Banpresto logos, Sofdec/ADX logos, the 3D intro movie, the title screen,
ranking tables, attract fights; two coins give CREDIT(S) 2; PRESS 1P START, World Map, ROUND, Goku vs
Android 18 at the Lookout: hits, 3- and 6-hit combos, damage, timer, K.O., CONTINUE?, GAME OVER and back to the
title. Sound throughout. Speed: faster than real time in menus, about 22-25 frames a second in fights on software
GL; a real GPU is needed, and that has not been tried (no Steam Deck here).

## The hardware

System 246/256 is a PlayStation 2 main board with Namco additions (MAME `namco/namcops2.cpp`):

* Emotion Engine: R5900 MIPS III CPU with 128-bit registers and SIMD, about 294 MHz
* VU0 and VU1 vector units (VU1 feeds the Graphics Synthesizer through its own DMA path)
* Graphics Synthesizer: draws flat, Gouraud and textured triangles
* I/O processor: an R3000 with cache
* SPU2: two PS1 SPUs, 2 MB of wave RAM, 48 kHz
* Namco parts: the 2 MB boot ROM (`r27v1602f.8g` for System 256), a security dongle in the cartridge
  slot (8 MB NAND plus spare area), the DVD drive (or hard disk on some games), the JVS I/O board

None of this exists in Zen1: there is no MIPS CPU, vector unit, GS or SPU2 code.

## State of other emulators (checked December 2026)

* **MAME**: `superdbz` runs on a skeleton driver: an R5000 CPU in place of the R5900, a 640x480 screen with
  nothing drawn, no IOP, no GS, no sound. Flags: `MACHINE_NOT_WORKING | MACHINE_NO_SOUND`. Useful for
  the set definition (files, CRCs, CHD SHA1) only.
* **Play!** (github.com/jpd002/Play-, BSD 2-Clause, C++): a full PS2 emulator with preliminary System
  2x6 support (dongle zip plus CHD per game, high-level BIOS so no boot ROM needed). It has its own
  compatibility tracker; Zen1 has not checked Super Dragon Ball Z's status there.
* **PCSX2** forks for 2x6 exist (GPL-3.0); they need the System 246/256 BIOS and the dongle dump.

## The user's files (checked against MAME's `superdbz`)

| File | Purpose | Check |
| --- | --- | --- |
| `superdbz.zip`: `db1verb.ic002` (8 MB), `db1verb_spr.ic002` (256 KB) | security dongle (NAND and spare area) | CRCs ae9aa06d, baae64a1, SHA1s match |
| `sys256.zip`: `r27v1602f.8g` (2 MB) | System 256 boot ROM | CRC b2a8eeb6, SHA1 matches |
| `superdbz/db1.chd` | DVD image (V-055127), CHD v5, 432,480,256 bytes of data | data SHA1 e126319d... matches |

The set is complete and consistent. Nothing has been modified or committed.

## What the probe shows (8 December 2026)

`tools/sys256/` holds a small program that boots the game with Play!'s core (commit `c15873b`) the way Play!'s
System 246/256 driver does: the dongle as `ac0:`/`mc0:`, the DVD from the CHD, boot `ac0:DBALOAD`, the EE
clock at 4/3 (from Play!'s `superdbz.arcadedef`). It renders with Play!'s OpenGL GS on an offscreen EGL
surface (Mesa's software GL works), saves frames, and takes scripted JVS input (coin = service, START, buttons).
Build: `tools/sys256/build-probe.sh WORKDIR`.

With the user's files (dongle, `db1.chd`), run headless on a 2-core cloud machine:

| Milestone | Result |
| --- | --- |
| Set, BIOS, dongle, DVD recognised | yes (Play! uses its own high-level BIOS; `sys256.zip` is not needed by it) |
| EE / IOP execute, DMA, GS | yes: the game's own program runs from the DVD |
| Security dongle | yes: read from the zip as Play! does |
| DVD image | yes, after a fix: the MAME CHD is in the hard-disk format (`GDDD`), which Play! rejected |
| Graphics | yes, after a fix: the game draws with `FBMSK = 0x00000001` and Play! dropped the whole red channel |
| Boot sequence | Japan-only notice, Sofdec/ADX logos, Banpresto logo, intro movie, title screen |
| Attract mode | 3D demo fights (Freeza vs Gohan on Namek), ranking tables |
| Coin and start | credits counted, game started |
| Gameplay | World Map, "Next stage: Android No.16", stage intro, Round 1 Goku vs Android 16: hits, combos, damage, knockdowns, timer |
| Sound | not checked (the probe has no sound output) |
| Speed | below full speed with software GL on 2 cores (about 20-60 frames a second); a real GPU is needed |

Driven by a script, not by a person. Screenshots are not committed (game content).

### Changes made to Play! (`tools/sys256/play-zen1.patch`)

0. `Iop_NamcoSys246.h`: `InsertCoin()`, so a coin goes to the JVS coin counter.

1. `ChdCdImageStream.cpp`: a CHD with hard-disk metadata (`GDDD`) is read as a 2048-byte-sector DVD, so MAME's
   System 246/256 DVD images load without conversion.
2. `GSH_OpenGL.cpp`: a colour channel is switched off only when all 8 bits of it are masked in `FBMSK`. Masking
   single bits is not emulated bit-exactly (the masked bit is overwritten), but whole channels are no longer
   lost.

## Realistic plan

Writing a PS2 from scratch is out of proportion. The realistic route is to build Play!'s core
(EE, VUs, IOP, GS renderer, SPU2, DVD and dongle handling) into Zen1 as a machine module, with Zen1's
own input, video presentation and audio output, not as an external program. Its BSD 2-Clause licence
allows this with attribution.

Milestones:

1. Hardware definition: the set, the BIOS, the CHD path. **Done** (recognition in the library).
2. Play!'s core builds and runs: EE, IOP, VUs, DMA, GS, dongle, DVD. **Done in the probe.**
3. Boot to gameplay with correct graphics. **Done in the probe** (two fixes above).
4. Machine module in Zen1 (Linux): Play!'s core fetched and built by Zen1's CMake, frames read back from its GS,
   the cabinet panel on JVS inputs and coins, SPU2 audio in Zen1's mixer. **Done.** Windows: not built.
5. Sound checked against the game (now: produced and at the right rate; not compared by ear).
6. Real play on the Steam Deck: speed (JIT on x86-64), input latency, a person playing full matches.
7. Status: experimental in the library now that 4 is done; "supported" only after 5 and 6.

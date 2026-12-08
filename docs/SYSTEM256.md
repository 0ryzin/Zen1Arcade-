# Namco System 256 (Super Dragon Ball Z): research and plan

Status: **not in Zen1 yet; reaches gameplay in a probe built on Play!'s core.** The Zen1 library lists the
set as unsupported with the reason until the machine module exists.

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
4. Machine module in Zen1: Play!'s core as a pinned submodule built by Zen1's CMake (Linux and Windows),
   a `sys256` machine that runs the core, renders the GS on Zen1's own OpenGL context (or reads frames back),
   maps the cabinet panel to the JVS inputs and coin, and feeds SPU2 audio to Zen1's mixer. **Next.**
5. Sound checked against the game.
6. Real play on the Steam Deck: speed (JIT on x86-64), input latency, a person playing full matches.
7. Status in the library changed from unsupported to experimental, only after 4-6.

# Namco System 256 (Super Dragon Ball Z): research and plan

Status: **not emulated**. Zen1 recognises the set and lists it as unsupported with the reason.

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

## Realistic plan

Writing a PS2 from scratch is out of proportion. The realistic route is to build Play!'s core
(EE, VUs, IOP, GS renderer, SPU2, DVD and dongle handling) into Zen1 as a machine module, with Zen1's
own input, video presentation and audio output, not as an external program. Its BSD 2-Clause licence
allows this with attribution.

Milestones, each tested on its own:

1. Hardware definition: the set, the BIOS, the CHD path (done: recognition only).
2. Core library builds inside Zen1's CMake on Linux and Windows (the JIT recompilers matter for speed on
   the Steam Deck).
3. EE and IOP execute; a homebrew test ELF runs.
4. Memory and DMA; GS renders a test program.
5. Dongle read and DVD (CHD) loading through Zen1's own file handling.
6. Boot of Super Dragon Ball Z to its first screen.
7. SPU2 audio through Zen1's mixer.
8. Gameplay: character select, fights, rounds; JVS inputs mapped to the cabinet panel.
9. Performance on the Steam Deck.

Estimated effort: several weeks for a first boot, more for reliable gameplay; Play! itself lists 2x6 support
as preliminary.

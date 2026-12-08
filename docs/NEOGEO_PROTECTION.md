# Neo Geo: protected cartridges and the watchdog

## What Zen1 emulates

| Part | Where | Notes |
| --- | --- | --- |
| SMA chip, Metal Slug 3 (green, `sma_mslug3`) | `machines/neogeo/neogeo_prot.cpp` | 68000 program decryption (data lines, address lines, relocation of the fixed part from 0x5d0000), scrambled bank select at 0x2fffe4, the protection read at 0x2fe446 (0x9a37). |
| CMC42 graphics chip | `neogeo_prot.cpp`, tables in `neogeo_cmc42_tables.inc` | Sprite ROM decryption (XOR plus address scramble, key 0xad for Metal Slug 3) and the fix layer taken from the end of the sprite ROMs. |
| Fix layer banking (Garou / Metal Slug 3 type) | `NeoGeoMachine::renderLine` | Each text row's 4 KB tile bank comes from markers the game writes at VRAM 0x7500/0x7580. |
| Watchdog | `NeoGeoMachine::runFrame` | Resets the CPUs, the sound chip, the LSPC and the latch after 3,244,030 master-clock cycles (about 0.135 s) without a write to 0x300001. Memory is kept. |

Algorithms, tables and timings follow MAME (BSD-3-Clause; devices/bus/neogeo/prot_sma.cpp, prot_cmc.cpp,
sma.cpp and snk/neogeo.cpp).

## Why Metal Slug 3 showed nothing

The set was never in Zen1's game list: the generator only took cartridges with no protection, so the zip
was not recognised. The ROMs themselves were fine. Adding the SMA and CMC42 code got the game running,
and then it sat on a black screen. Traced through the game's own code, that was the game's copy check:

1. At first boot it initialises its backup RAM, then counts down 200,000 loops (about 0.3 s) without
   kicking the watchdog (code at 0x2c28).
2. On a real board the watchdog resets the machine inside that loop.
3. If nothing resets the machine, the game writes 1 to backup RAM 0xd00100 and from then on shows
   "WARNING: THIS ROM CARTRIDGE IS FOR USE WITH ORIGINAL SNK BOARDS ONLY" (check at 0x36b96).

Zen1 ignored watchdog writes, so it behaved like a bootleg board. With the watchdog emulated the reset
happens once, as on hardware, and the game goes on to its attract mode.

The flag lives in backup RAM (saved as `Saves/mslug3.nv`). A save written by a build without the watchdog
would keep the warning; no released Zen1 build ran Metal Slug 3, so no user can have one.

## Metal Slug 2 showed the same warning

Metal Slug 2 has no protection chip (MAME lists it as a plain `neobase` cartridge), but it runs the same
watchdog test. Checked with the user's `mslug2` set (all ten files match MAME) and their BIOS zip: with the
watchdog switched off Zen1 shows exactly "WARNING ... THIS ROM CARTRIDGE IS FOR USE WITH ORIGINAL SNK BOARDS ONLY";
with it on, the watchdog resets the board once during boot and the game runs (attract mode, coins, start, 15
minutes of scripted play with continues). The flag the game writes is the same backup RAM word, 0xd00100. The
BIOS, MVS mode, ROM loading and parent/BIOS resolution were all correct; the watchdog was the only cause.

### Saves written before the watchdog

A game that failed the test wrote the flag into backup RAM, which Zen1 keeps in `Saves/<set>.nv`, so the warning
would have stayed after updating. Backup RAM files now end with a 16-byte marker (`ZEN1-NG-WDOG-v1`). A file
without it was written by a build that could not pass the test, so when such a file is loaded the flag word
0xd00100 is cleared (only if it is set); nothing else in it changes, and the file is written back with the marker.
Files with the marker are loaded as they are.

## BIOS archives under other names

BIOS files were always found by CRC in any zip, but the library recognised a BIOS archive only by its file name,
so `Neo Geo.zip` appeared as an unplayable game. The scan now recognises BIOS zips by their contents
(`emu::biosSetInZip`: the Neo Geo fix layer, sound driver, zoom table and BIOS chips; the QSound DSP ROM; the
System 256 boot ROM) and never lists them as games.

## Adding more protected games

`tools/gen_neogeo_games.py` takes a protected game only when its MAME machine config is in `PROTECTED`.
KOF99, Garou, KOF2000 and Metal Slug 3 (earlier, white SMA, `mslug3a`) use the same chips with other
keys and tables. They stay out until each has been run with a real ROM set.

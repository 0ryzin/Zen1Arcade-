# Neo Geo: protected cartridges and the watchdog

## What Zen1 emulates

| Part | Where | Notes |
| --- | --- | --- |
| SMA chip, Metal Slug 3 (green, `sma_mslug3`) | `machines/neogeo/neogeo_prot.cpp` | 68000 program decryption (data lines, address lines, relocation of the fixed part from 0x5d0000), scrambled bank select at 0x2fffe4, the protection read at 0x2fe446 (0x9a37). |
| CMC42 graphics chip | `neogeo_prot.cpp`, tables in `neogeo_cmc42_tables.inc` | Sprite ROM decryption (XOR plus address scramble, key 0xad for Metal Slug 3) and the fix layer taken from the end of the sprite ROMs. |
| CMC50 graphics and Z80 chip (Metal Slug 4 `pcm2_mslug4`, Metal Slug 5 `pvc_mslug5`) | `neogeo_prot.cpp`, tables in `neogeo_cmc50_tables.inc` | Sprite decryption with the CMC50 ("kof2000") tables (keys 0x31 and 0x19), the fix layer from the end of the sprite ROMs, and the M1 Z80 program decrypted with a key made from the checksum of its first 64 KB. A 48 MB sprite set (Metal Slug 4) uses MAME's 32 MB + 16 MB address clamp. |
| NEO-PCM2 sample chip | `neogeo_prot.cpp` | Metal Slug 4: 16-bit words swapped inside 8-byte groups. Metal Slug 5: the later address and XOR scramble (MAME's `swap` with table 2). |
| NEO-PVC chip (Metal Slug 5) | `neogeo_prot.cpp` (`PvcRam`), hooked in `NeoGeoMachine::read16/write16/write8` | 68000 program decryption; 8 KB of cartridge RAM at 0x2fe000-0x2fffff over the bank window; the palette helper (a write to 0x2fffe0 unpacks a colour, 0x2fffe8/0x2fffea pack one); bank selection from the bytes at 0x2ffff1-0x2ffff3. |
| Bootleg fix layer (Metal Slug 6 bootleg, `boot_mslug3b6`) | `neogeo_prot.cpp` | Bits of each fix-layer byte reordered (MAME's sx_decrypt type 2); graphics are Metal Slug 3's (CMC42, key 0xad) and its sound is Metal Slug 3's, taken from mslug3.zip. |
| Fix layer banking (Garou / Metal Slug 3 type) | `NeoGeoMachine::renderLine` | Each text row's 4 KB tile bank comes from markers the game writes at VRAM 0x7500/0x7580. Metal Slug 4 and 5 use it too (MAME's bank type 1). |
| Watchdog | `NeoGeoMachine::runFrame` | Resets the CPUs, the sound chip, the LSPC and the latch after 3,244,030 master-clock cycles (about 0.135 s) without a write to 0x300001. Memory is kept. |

Algorithms, tables and timings follow MAME (BSD-3-Clause; devices/bus/neogeo/prot_sma.cpp, prot_cmc.cpp,
prot_pcm2.cpp, prot_pvc.cpp, prot_misc.cpp, sma.cpp, pvc.cpp and snk/neogeo.cpp).

MAME's PVC decryption runs on the program region as loaded, in big-endian byte order, so its
`BYTE_XOR_LE(i)` is `i ^ 1` in Zen1's big-endian buffer. Read naively, as a 68000 address, it
gives a program whose header is off by one byte. The check that settles it: the decrypted
cartridge header at 0x100 reads "NEO-GEO" and the game number 0268.

## Metal Slug 4, 5 and "Metal Slug 6" (bootleg)

| Set | What it is | Files |
| --- | --- | --- |
| `mslug4` | Metal Slug 4, NGM-2630 (MVS) | mslug4.zip; MAME's `263-p1.p1` may be named `263-pg1.bin` (found by its CRC) |
| `mslug5` | Metal Slug 5, NGM-2680 | mslug5.zip |
| `mslug3b6` | "Metal Slug 6", a bootleg hack of Metal Slug 3 on Neo Geo hardware | mslug3b6.zip (program and fix layer) plus mslug3.zip (graphics, sound) |

All need neogeo.zip. The real **Metal Slug 6 is a Sammy Atomiswave game** (SH-4, PowerVR2, AICA). Zen1
does not emulate the Atomiswave, and it does not list `mslug6`: it would need the game set and
`awbios.zip`, plus a Dreamcast-class core.

Tested with the real sets (every file CRC-checked against MAME), by script, not by a person:

- **Metal Slug 4:** logos, intro, title, attract; coin and start, Soldier Select, Mission 1 (the city, the
  motorbike chase, helicopters), deaths, continues, game over and a second game. 10 and 15-minute runs
  without a crash, with sound throughout.
- **Metal Slug 5:** SNK Playmore logo, title, attract demo (later stages: subway, a boss); coin and start,
  Mission 1 (canoes, the waterfall, the boat chase, the temple and its stairs), 15 minutes, sound throughout.
- **Metal Slug 6 bootleg:** title, How to Play, then in 15 minutes the desert, the warehouse, a boss, snow,
  ruins, a ship, jungle boats, a canyon and an underwater stage, with sound.

Not checked: the last missions and final bosses, two players, the Steam Deck and the cabinet.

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
KOF99, Garou, KOF2000, KOF2003, SNK vs Capcom, Metal Slug 3 (earlier, white SMA, `mslug3a`) and the
Metal Slug 4/5 AES (`mslug4h`, `mslug5h`) and bootleg revisions use the same chips with other keys and
tables. They stay out until each has been run with a real ROM set.

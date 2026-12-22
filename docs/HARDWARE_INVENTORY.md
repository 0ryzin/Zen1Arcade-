# Arcade hardware inventory

Written by `tools/gen_hardware_inventory.py`. Game counts come from MAME's drivers (December 2026); the rest is Zen1's assessment.

| Status | Meaning |
|---|---|
| Implemented | The hardware is in Zen1; no real game has been run on it here. |
| Verified | Implemented, and at least one real game was run from its own files (scripted runs, not a person playing). |
| Partial | Some games or boards of the family run. |
| Researched | There is a realistic way to do it. |
| Not implemented | Nothing yet, and a new CPU core or 3D system is needed. |
| Blocked | Nothing suitable to build on. |


## Early and 8-bit

| Hardware | Status | CPU | Graphics | Sound | In Zen1 now | Can build on | Difficulty | Missing | Games in MAME | Examples |
|---|---|---|---|---|---|---|---|---|---|---|
| **Pac-Man** (Namco / Midway, 1980) | Implemented | Z80 | tiles, 8 sprites | Namco WSG | Pac-Man, Ms. Pac-Man, Puck Man | MAME driver (BSD) | Low | other games on the board (Crush Roller, Pac-Man Plus...): small additions | 27 (+125) | Crush Roller, Pac-Man Plus, Eyes |
| **Galaxian** (Namco, 1979) | Implemented | Z80 | column-scrolled tiles, sprites, star field | analogue | Galaxian and 4 sets; sound approximated | MAME (BSD) | Low | many boards built on it | 55 (+239) | Moon Cresta, Mr. Do's cousins, Uniwar S |
| **Konami Frogger / Scramble / Super Cobra** (Konami, 1981) | Implemented | 2x Z80 | Galaxian video | 1-2 AY-3-8910 | NEW: 24 sets. Tested with hand-written programs only, no real ROMs yet; AY filters not reproduced | MAME (BSD) | Low | Amidar, Turtles, The End: same parts, other memory maps | - | Frogger, Scramble, Super Cobra |
| **Galaga / Dig Dug / Bosconian** (Namco, 1981) | Researched | 3x Z80 | tiles, 64 sprites, 05xx stars | WSG + 54xx noise | Z80 and WSG exist | MAME (BSD) | Medium | Namco 51xx/53xx/54xx MCUs (MB88 core, whose ROMs the user must have) | 5 (+25) | Galaga, Dig Dug, Xevious, Bosconian |
| **Donkey Kong** (Nintendo, 1981-83) | Verified | Z80 + I8035 | tiles, sprites | I8035 DAC + analogue circuits | Donkey Kong runs with the real ROMs | MAME (BSD) | Low | Donkey Kong Jr., DK 3 (2A03 sound), Mario Bros. | 11 (+35) | Donkey Kong Jr., Donkey Kong 3, Mario Bros. |
| **Midway 8080** (Midway / Taito, 1975-80) | Researched | 8080 | 1-bit bitmap | analogue / samples | Z80 core runs 8080 code | MAME (BSD) | Low (sound: medium) | analogue sound per game | 51 (+115) | Space Invaders, Sea Wolf, Boot Hill |
| **Williams 6809** (Williams, 1980-85) | Not implemented | 6809 + 6800 | bitmap, blitter | DAC (6808 program) | - | MAME (BSD) | Medium | 6809 and 6800/6808 cores | 20 (+38) | Defender, Robotron, Joust, Stargate |
| **Midway MCR** (Bally Midway, 1981-86) | Researched | Z80 | tiles, sprites | Z80 + 2x AY (SSIO) | every chip type exists | MAME (BSD) | Low-medium | SSIO board, Z80 CTC | 14 (+20) | Tron, Tapper, Satan's Hollow, Domino Man |
| **Atari 6502 vector and raster** (Atari, 1979-84) | Not implemented | 6502 | vector / tiles | POKEY, discrete | - | MAME (BSD) | Medium | arcade 6502 core, POKEY, vector renderer | 11 (+43) | Asteroids, Centipede, Missile Command, Tempest |
| **Taito 8-bit** (Taito, 1980-87) | Researched | Z80 | tiles, sprites, bitmaps | AY / YM2203 / YM3526 | Z80, AY, YM2203 | MAME (BSD) | Medium | 68705/6801 MCUs, YM3526 | 23 (+58) | Bubble Bobble, Arkanoid, Elevator Action, Jungle King |
| **Konami 6809 era** (Konami, 1982-88) | Researched | Z80 / 6809 / 6309 | custom tiles | AY, YM2151, SN76489 | Time Pilot and Pooyan need only parts Zen1 has (this sound board) | MAME (BSD) | Low (Time Pilot, Pooyan) to medium | 6809/6309 cores, K007121 | 13 (+33) | Time Pilot, Pooyan, Gyruss, Track & Field, Contra |
| **Capcom 8-bit** (Capcom, 1984-88) | Partial | Z80 (some 6809) | tiles, sprites | AY / YM2203 | 1942 | MAME (BSD) | Low-medium | a video module per board; 6809 for Ghosts'n Goblins | 19 (+78) | 1943, Commando, Gun.Smoke, Black Tiger, Ghosts'n Goblins |
| **Technos, Data East, Irem 8-bit** (various, 1982-88) | Not implemented | 6309, 6502, Z80 | tiles, sprites | YM2151, YM3526, MSM5205 | - | MAME (BSD) | Medium | 6309, 6502, 6803 cores | 34 (+47) | Double Dragon, BurgerTime, Kung-Fu Master, Moon Patrol |

## Capcom 16-bit

| Hardware | Status | CPU | Graphics | Sound | In Zen1 now | Can build on | Difficulty | Missing | Games in MAME | Examples |
|---|---|---|---|---|---|---|---|---|---|---|
| **CPS-1** (Capcom, 1988-92) | Implemented | 68000 + Z80 | 3 tile layers, sprites | YM2151 + OKI6295 | 136 sets | MAME (BSD) | - | - | - | Street Fighter II, Final Fight, Strider |
| **CPS-1 with QSound** (Capcom, 1992-93) | Implemented | 68000 + Kabuki Z80 | CPS-1 | QSound | NEW: 18 sets. Decryption checked byte for byte against MAME; tested with hand-written programs only, no real ROMs yet | MAME (BSD) | - | players 3 and 4 | - | Cadillacs and Dinosaurs, The Punisher, Warriors of Fate, Slam Masters |
| **CPS-2** (Capcom, 1993-2003) | Verified | encrypted 68000 + Z80 | CPS-1 layers, own sprites | QSound | 291 sets; Super Street Fighter II run with the real ROMs | MAME (BSD) | - | paddle games, network board | 40 (+284) | SSF2T, SF Alpha, Marvel vs. Capcom |
| **CPS-3** (Capcom, 1996-99) | Researched | SH-2 (encrypted) | zooming sprites, tiles | 16-channel PCM | - | MAME (BSD); ares' SH-2 (ISC) is in Zen1's tree | Medium | SH-2 wiring, SCSI CD / flash loading | 7 (+54) | Street Fighter III, JoJo's, Red Earth |

## SNK

| Hardware | Status | CPU | Graphics | Sound | In Zen1 now | Can build on | Difficulty | Missing | Games in MAME | Examples |
|---|---|---|---|---|---|---|---|---|---|---|
| **Neo Geo MVS / AES** (SNK, 1990-2004) | Verified | 68000 + Z80 | sprites only + fix layer | YM2610 | 126 sets; Metal Slug 1-5 run with the real ROMs | MAME (BSD) | - | some late protections, memory card | 160 (+119) | Metal Slug, King of Fighters, Samurai Shodown |
| **Neo Geo CD** (SNK, 1994) | Researched | 68000 + Z80 | Neo Geo | YM2610 + CD audio | - | MAME (BSD) | Medium | CD images, its BIOS | - | the same games, with loading |
| **SNK triple-Z80, Alpha 68K** (SNK / Alpha, 1985-90) | Researched | 3x Z80 / 68000 | tiles, sprites | YM3526, Y8950 | Z80, 68000 | MAME (BSD) | Medium | YM3526/Y8950, rotary sticks | 26 (+47) | Ikari Warriors, Athena, Psycho Soldier, Time Soldiers |

## Sega

| Hardware | Status | CPU | Graphics | Sound | In Zen1 now | Can build on | Difficulty | Missing | Games in MAME | Examples |
|---|---|---|---|---|---|---|---|---|---|---|
| **System 1 / System 2** (Sega, 1983-88) | Researched | encrypted Z80 + Z80 | tiles, sprites | 2x SN76489 | Z80 with separate opcode decryption (new) | MAME (BSD) | Low-medium | SN76489, collision hardware | 28 (+64) | Wonder Boy, Flicky, Choplifter, Pitfall II |
| **System 16A / 16B** (Sega, 1985-90) | Researched | 68000 (FD1089/FD1094) + Z80 | 2 tile layers, zooming sprites | YM2151, uPD7759 | 68000 with decryption, Z80, YM2151 | MAME (BSD) | Medium | Sega tilemap and sprite chips, uPD7759, memory mapper | 42 (+139) | Golden Axe, Altered Beast, Shinobi, Alien Syndrome |
| **OutRun, X-Board, Y-Board** (Sega, 1986-91) | Researched | 2-3x 68000 + Z80 | System 16 + road, sprite scaling | YM2151 + SegaPCM | 68000, Z80, YM2151 | MAME (BSD) | Medium-high | road chip, SegaPCM, analogue controls | 18 (+72) | OutRun, After Burner II, Super Hang-On, Power Drift |
| **System 18 / 24 / 32** (Sega, 1988-94) | Not implemented | 68000 / V60 | tiles, sprites, VDP | YM3438, RF5C68 | 68000 | MAME (BSD) | Medium to high | V60 core for System 32 | 46 (+87) | Shadow Dancer, Alien Storm, Golden Axe II (ROTDA), OutRunners |
| **Model 1 / 2 / 3** (Sega, 1992-99) | Not implemented | V60 / i960 / PowerPC | polygons | 68000 + SCSP | - | Supermodel (GPL-3) for Model 3; MAME for 1 and 2 | Very high; Model 3 via Supermodel: high | whole cores; Supermodel is the realistic route | 15 (+24) | Virtua Racing, Daytona USA, Virtua Fighter 3, Sega Rally |
| **ST-V** (Sega, 1995-98) | Researched | 2x SH-2 | Saturn VDP1/VDP2 | SCSP | - | Ymir (GPL-3), Mednafen (GPL-2) | High | a Saturn core, BIOS | 45 (+7) | Die Hard Arcade, Radiant Silvergun |
| **Naomi / Naomi 2 / Atomiswave** (Sega / Sammy, 1998-2005) | Partial | SH-4 | PowerVR2 (2 of them on Naomi 2) | AICA | Atomiswave: Metal Slug 6 runs with the real ROMs, through Flycast | Flycast (GPL-2), already in Zen1 | Low-medium: Flycast does Naomi too | Naomi sets, BIOS, GD-ROM images, analogue controls | 226 (+117) | Marvel vs. Capcom 2, Crazy Taxi, Ikaruga, Dolphin Blue |

## Namco

| Hardware | Status | CPU | Graphics | Sound | In Zen1 now | Can build on | Difficulty | Missing | Games in MAME | Examples |
|---|---|---|---|---|---|---|---|---|---|---|
| **System 1 / System 2** (Namco, 1986-93) | Not implemented | 6809 / 2x 68000 | tiles, sprites, roz | YM2151 + C140 | 68000, YM2151 | MAME (BSD) | Medium-high | 6809, HD63701, C140 | 48 (+53) | Pac-Mania, Splatterhouse, Assault, Final Lap |
| **System 21 / 22 / 23** (Namco, 1988-99) | Not implemented | 68000/68020/MIPS + DSPs | polygons | C140/C352 | - | MAME (BSD) | Very high | TMS320 DSPs, 3D hardware | 32 (+43) | Ridge Racer, Time Crisis, Cyber Commando |
| **System 11 / 12** (Namco, 1994-99) | Researched | R3000A (PlayStation) | PlayStation GPU | C352 | - | MAME (BSD), DuckStation is not GPL-compatible now | High | a PlayStation core | 37 (+53) | Tekken 1-3, Soulcalibur |
| **System 246 / 256** (Namco, 2001-08) | Partial | Emotion Engine | Graphics Synthesizer | SPU2 | Super Dragon Ball Z runs with the real files, through Play! (experimental) | Play! (BSD), already in Zen1 | Low per game that Play! runs | each game's dongle and disc | none run by MAME yet | Tekken 5, Soulcalibur II, Time Crisis 3 |

## Atari and Midway later

| Hardware | Status | CPU | Graphics | Sound | In Zen1 now | Can build on | Difficulty | Missing | Games in MAME | Examples |
|---|---|---|---|---|---|---|---|---|---|---|
| **Atari System 1 / 2, Gauntlet** (Atari, 1984-90) | Not implemented | 68010 / T-11 | tiles, motion objects | YM2151, POKEY, TMS5220 | 68000 core also does the 68010; YM2151 | MAME (BSD) | Medium | 6502, POKEY, TMS5220, slapstic protection | 14 (+74) | Gauntlet, Marble Madness, Paperboy, Road Runner |
| **Atari polygon, GT** (Atari, 1988-95) | Not implemented | TMS34010, 68020 | polygons | DSP | - | MAME (BSD) | Very high | DSPs | 14 (+67) | Hard Drivin', Primal Rage |
| **Midway Y / T / Wolf Unit** (Midway, 1988-97) | Researched | TMS34010 | bitmap, blitter | 6809 + YM2151 / DCS | YM2151, OKI6295 | MAME (BSD) | High | TMS34010 core, 6809, ADSP-2105 (DCS) | 20 (+92) | Mortal Kombat 1-3, NBA Jam, Smash TV, Terminator 2 |
| **Midway Seattle, Vegas; Killer Instinct** (Midway, 1994-2001) | Not implemented | MIPS | 3dfx Voodoo / bitmap | DCS | - | MAME (BSD) | Very high (Killer Instinct: high) | MIPS recompiler, Voodoo | 25 (+15) | San Francisco Rush, NFL Blitz, Killer Instinct |

## Other 16-bit and 3D

| Hardware | Status | CPU | Graphics | Sound | In Zen1 now | Can build on | Difficulty | Missing | Games in MAME | Examples |
|---|---|---|---|---|---|---|---|---|---|---|
| **Konami 68000 boards** (Konami, 1988-94) | Researched | 68000 / 6809 family | K052109, K051960, K053245 | K007232, K053260 + YM2151 | 68000, Z80, YM2151 | MAME (BSD) | Medium-high, shared by many games | Konami video and PCM chips | 15 (+76) | Turtles in Time, Sunset Riders, The Simpsons, X-Men |
| **Konami later (GX, System 573, Hornet)** (Konami, 1994-2002) | Not implemented | 68020 / PlayStation / PowerPC | tiles / polygons | various | - | MAME (BSD) | Very high | whole cores | 43 (+78) | Dance Dance Revolution, Silent Scope |
| **Taito F2 / B / Z / X** (Taito, 1987-94) | Researched | 68000 + Z80 | TC0100SCN family | YM2610 | 68000, Z80, YM2610: only the video chips are missing | MAME (BSD) | Medium | Taito tile and sprite chips | 57 (+97) | Growl, Final Blow, Night Striker, Chase H.Q. |
| **Taito F3** (Taito, 1992-97) | Not implemented | 68EC020 + 68000 | 4 layers, sprites | ES5505 | 68000 | MAME (BSD) | High | 68020 mode, Ensoniq sound | 35 (+63) | Bubble Bobble II, RayForce, Darius Gaiden |
| **Taito Type X** (Taito, 2004-) | Blocked | PC | PC | PC | - | none suitable | - | Windows PCs: not something to emulate | - | The King of Fighters XIII, Street Fighter IV |
| **Irem M72 / M92** (Irem, 1987-94) | Researched | V30 / V33 | 2-3 layers, sprites | YM2151 + DAC / GA20 | Z80, YM2151 | MAME (BSD); ares' V30MZ (ISC) is a start | Medium | V30/V33 core, M92 sound encryption | 26 (+61) | R-Type, In the Hunt, Undercover Cops, Ninja Baseball Bat Man |
| **Toaplan 1 / 2, Cave** (Toaplan / Cave, 1987-2002) | Researched | 68000 (+ Z80) | GP9001 / Cave sprites | YM3812, YM2151, OKI6295, YMZ280B | 68000, YM2151, OKI6295 | MAME (BSD) | Medium | GP9001, YM3812 or YMZ280B | 34 (+75) | Truxton, Batsugun, DoDonPachi, ESP Ra.De. |
| **Data East, Technos 16-bit** (Data East / Technos, 1986-94) | Researched | 68000 / HuC6280 | tiles, sprites | YM2151, YM2203, OKI6295 | Double Dragon 3, The Combatribes and WWF WrestleFest need no new chips | MAME (BSD) | Low (Double Dragon 3 board) to medium | Data East tile chips, HuC6280 | 16 (+56) | WWF WrestleFest, The Combatribes, Bad Dudes, Caveman Ninja |
| **IGS PGM** (IGS, 1997-2005) | Researched | 68000 + Z80 (+ ARM7) | tiles, sprites | ICS2115 | 68000, Z80 | MAME (BSD) | Medium | ICS2115, ARM protection chips, its BIOS | 25 (+99) | Knights of Valour, DoDonPachi II, Demon Front |
| **Sony ZN, Taito FX-1, other PlayStation boards** (various, 1995-2000) | Researched | R3000A | PlayStation GPU | SPU + others | - | MAME (BSD), Mednafen (GPL-2) | High | a PlayStation core (also unlocks Namco System 11/12) | 38 (+66) | Street Fighter EX, Bloody Roar |

## What the numbers say

MAME runs 5268 different arcade games (not counting 8562 other versions) on 1123 drivers.

Boards ranked for the next updates, by known games per amount of new work:

1. **Konami Time Pilot, Pooyan, Amidar, Turtles**: the sound board Zen1 gained in this update, small video modules.
2. **Technos Double Dragon 3 board** (WWF WrestleFest, The Combatribes, Double Dragon 3): every chip is already in Zen1.
3. **Capcom 1943, Commando, Gun.Smoke, Black Tiger**: Z80 and YM2203, one video module each.
4. **Naomi through Flycast**: the core is already inside Zen1 for Metal Slug 6. Marvel vs. Capcom 2, Crazy Taxi, Ikaruga.
5. **Sega System 16** (Golden Axe, Shinobi, Altered Beast): then most of OutRun and After Burner.
6. **Konami 68000 boards** (Turtles in Time, Sunset Riders, The Simpsons): shared custom chips, many favourites.
7. **A 6809 core**: opens Williams, Konami's 6809 games and Ghosts'n Goblins at once.
8. **Midway T-Unit** (Mortal Kombat): two new processors; big, but among the most wanted.

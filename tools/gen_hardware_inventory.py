#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes docs/HARDWARE_INVENTORY.md. Usage: tools/gen_hardware_inventory.py MAME/src/mame > docs/HARDWARE_INVENTORY.md

Game counts are counted from MAME's drivers (parent sets MAME runs; clones in brackets). Status,
difficulty and the comments are Zen1's own and are kept here, by hand.
"""
import collections
import sys

import gen_arcade_index as index

I, V, P, R, N, B = "Implemented", "Verified", "Partial", "Researched", "Not implemented", "Blocked"
# section, name, maker, years, drivers, CPU, graphics, sound, status, Zen1 now, open source to build on, difficulty, missing, games
ROWS = [
 ("Early and 8-bit", "Pac-Man", "Namco / Midway", "1980", ["pacman/pacman"], "Z80", "tiles, 8 sprites", "Namco WSG", I, "Pac-Man, Ms. Pac-Man, Puck Man", "MAME driver (BSD)", "Low", "other games on the board (Crush Roller, Pac-Man Plus...): small additions", "Crush Roller, Pac-Man Plus, Eyes"),
 ("Early and 8-bit", "Galaxian", "Namco", "1979", ["galaxian/galaxian"], "Z80", "column-scrolled tiles, sprites, star field", "analogue", I, "Galaxian and 4 sets; sound approximated", "MAME (BSD)", "Low", "many boards built on it", "Moon Cresta, Mr. Do's cousins, Uniwar S"),
 ("Early and 8-bit", "Konami Frogger / Scramble / Super Cobra", "Konami", "1981", [], "2x Z80", "Galaxian video", "1-2 AY-3-8910", I, "NEW: 24 sets. Tested with hand-written programs only, no real ROMs yet; AY filters not reproduced", "MAME (BSD)", "Low", "Amidar, Turtles, The End: same parts, other memory maps", "Frogger, Scramble, Super Cobra"),
 ("Early and 8-bit", "Galaga / Dig Dug / Bosconian", "Namco", "1981", ["namco/galaga", "namco/digdug", "namco/xevious", "namco/bosco"], "3x Z80", "tiles, 64 sprites, 05xx stars", "WSG + 54xx noise", R, "Z80 and WSG exist", "MAME (BSD)", "Medium", "Namco 51xx/53xx/54xx MCUs (MB88 core, whose ROMs the user must have)", "Galaga, Dig Dug, Xevious, Bosconian"),
 ("Early and 8-bit", "Donkey Kong", "Nintendo", "1981-83", ["nintendo/dkong"], "Z80 + I8035", "tiles, sprites", "I8035 DAC + analogue circuits", V, "Donkey Kong runs with the real ROMs", "MAME (BSD)", "Low", "Donkey Kong Jr., DK 3 (2A03 sound), Mario Bros.", "Donkey Kong Jr., Donkey Kong 3, Mario Bros."),
 ("Early and 8-bit", "Midway 8080", "Midway / Taito", "1975-80", ["midw8080/8080bw", "midw8080/mw8080bw"], "8080", "1-bit bitmap", "analogue / samples", R, "Z80 core runs 8080 code", "MAME (BSD)", "Low (sound: medium)", "analogue sound per game", "Space Invaders, Sea Wolf, Boot Hill"),
 ("Early and 8-bit", "Williams 6809", "Williams", "1980-85", ["williams/williams"], "6809 + 6800", "bitmap, blitter", "DAC (6808 program)", N, "-", "MAME (BSD)", "Medium", "6809 and 6800/6808 cores", "Defender, Robotron, Joust, Stargate"),
 ("Early and 8-bit", "Midway MCR", "Bally Midway", "1981-86", ["bally/mcr"], "Z80", "tiles, sprites", "Z80 + 2x AY (SSIO)", R, "every chip type exists", "MAME (BSD)", "Low-medium", "SSIO board, Z80 CTC", "Tron, Tapper, Satan's Hollow, Domino Man"),
 ("Early and 8-bit", "Atari 6502 vector and raster", "Atari", "1979-84", ["atari/asteroid", "atari/centiped", "atari/missile", "atari/tempest"], "6502", "vector / tiles", "POKEY, discrete", N, "-", "MAME (BSD)", "Medium", "arcade 6502 core, POKEY, vector renderer", "Asteroids, Centipede, Missile Command, Tempest"),
 ("Early and 8-bit", "Taito 8-bit", "Taito", "1980-87", ["taito/taitosj", "taito/bublbobl", "taito/arkanoid"], "Z80", "tiles, sprites, bitmaps", "AY / YM2203 / YM3526", R, "Z80, AY, YM2203", "MAME (BSD)", "Medium", "68705/6801 MCUs, YM3526", "Bubble Bobble, Arkanoid, Elevator Action, Jungle King"),
 ("Early and 8-bit", "Konami 6809 era", "Konami", "1982-88", ["konami/gyruss", "konami/trackfld", "konami/contra", "konami/timeplt", "konami/tutankhm", "konami/rocnrope", "konami/pooyan"], "Z80 / 6809 / 6309", "custom tiles", "AY, YM2151, SN76489", R, "Time Pilot and Pooyan need only parts Zen1 has (this sound board)", "MAME (BSD)", "Low (Time Pilot, Pooyan) to medium", "6809/6309 cores, K007121", "Time Pilot, Pooyan, Gyruss, Track & Field, Contra"),
 ("Early and 8-bit", "Capcom 8-bit", "Capcom", "1984-88", ["capcom/1942", "capcom/1943", "capcom/commando", "capcom/gunsmoke", "capcom/gng", "capcom/blktiger", "capcom/sidearms", "capcom/lwings", "capcom/vulgus"], "Z80 (some 6809)", "tiles, sprites", "AY / YM2203", P, "1942", "MAME (BSD)", "Low-medium", "a video module per board; 6809 for Ghosts'n Goblins", "1943, Commando, Gun.Smoke, Black Tiger, Ghosts'n Goblins"),
 ("Early and 8-bit", "Technos, Data East, Irem 8-bit", "various", "1982-88", ["technos/ddragon", "technos/renegade", "dataeast/btime", "irem/m62", "irem/m52"], "6309, 6502, Z80", "tiles, sprites", "YM2151, YM3526, MSM5205", N, "-", "MAME (BSD)", "Medium", "6309, 6502, 6803 cores", "Double Dragon, BurgerTime, Kung-Fu Master, Moon Patrol"),
 ("Capcom 16-bit", "CPS-1", "Capcom", "1988-92", [], "68000 + Z80", "3 tile layers, sprites", "YM2151 + OKI6295", I, "136 sets", "MAME (BSD)", "-", "-", "Street Fighter II, Final Fight, Strider"),
 ("Capcom 16-bit", "CPS-1 with QSound", "Capcom", "1992-93", [], "68000 + Kabuki Z80", "CPS-1", "QSound", I, "NEW: 18 sets. Decryption checked byte for byte against MAME; tested with hand-written programs only, no real ROMs yet", "MAME (BSD)", "-", "players 3 and 4", "Cadillacs and Dinosaurs, The Punisher, Warriors of Fate, Slam Masters"),
 ("Capcom 16-bit", "CPS-2", "Capcom", "1993-2003", ["capcom/cps2"], "encrypted 68000 + Z80", "CPS-1 layers, own sprites", "QSound", V, "291 sets; Super Street Fighter II run with the real ROMs", "MAME (BSD)", "-", "paddle games, network board", "SSF2T, SF Alpha, Marvel vs. Capcom"),
 ("Capcom 16-bit", "CPS-3", "Capcom", "1996-99", ["capcom/cps3"], "SH-2 (encrypted)", "zooming sprites, tiles", "16-channel PCM", R, "-", "MAME (BSD); ares' SH-2 (ISC) is in Zen1's tree", "Medium", "SH-2 wiring, SCSI CD / flash loading", "Street Fighter III, JoJo's, Red Earth"),
 ("SNK", "Neo Geo MVS / AES", "SNK", "1990-2004", ["snk/neogeo"], "68000 + Z80", "sprites only + fix layer", "YM2610", V, "126 sets; Metal Slug 1-5 run with the real ROMs", "MAME (BSD)", "-", "some late protections, memory card", "Metal Slug, King of Fighters, Samurai Shodown"),
 ("SNK", "Neo Geo CD", "SNK", "1994", [], "68000 + Z80", "Neo Geo", "YM2610 + CD audio", R, "-", "MAME (BSD)", "Medium", "CD images, its BIOS", "the same games, with loading"),
 ("SNK", "SNK triple-Z80, Alpha 68K", "SNK / Alpha", "1985-90", ["snk/snk", "alpha/alpha68k"], "3x Z80 / 68000", "tiles, sprites", "YM3526, Y8950", R, "Z80, 68000", "MAME (BSD)", "Medium", "YM3526/Y8950, rotary sticks", "Ikari Warriors, Athena, Psycho Soldier, Time Soldiers"),
 ("Sega", "System 1 / System 2", "Sega", "1983-88", ["sega/system1"], "encrypted Z80 + Z80", "tiles, sprites", "2x SN76489", R, "Z80 with separate opcode decryption (new)", "MAME (BSD)", "Low-medium", "SN76489, collision hardware", "Wonder Boy, Flicky, Choplifter, Pitfall II"),
 ("Sega", "System 16A / 16B", "Sega", "1985-90", ["sega/segas16a", "sega/segas16b"], "68000 (FD1089/FD1094) + Z80", "2 tile layers, zooming sprites", "YM2151, uPD7759", R, "68000 with decryption, Z80, YM2151", "MAME (BSD)", "Medium", "Sega tilemap and sprite chips, uPD7759, memory mapper", "Golden Axe, Altered Beast, Shinobi, Alien Syndrome"),
 ("Sega", "OutRun, X-Board, Y-Board", "Sega", "1986-91", ["sega/segaorun", "sega/segaxbd", "sega/segaybd"], "2-3x 68000 + Z80", "System 16 + road, sprite scaling", "YM2151 + SegaPCM", R, "68000, Z80, YM2151", "MAME (BSD)", "Medium-high", "road chip, SegaPCM, analogue controls", "OutRun, After Burner II, Super Hang-On, Power Drift"),
 ("Sega", "System 18 / 24 / 32", "Sega", "1988-94", ["sega/segas18", "sega/segas24", "sega/segas32"], "68000 / V60", "tiles, sprites, VDP", "YM3438, RF5C68", N, "68000", "MAME (BSD)", "Medium to high", "V60 core for System 32", "Shadow Dancer, Alien Storm, Golden Axe II (ROTDA), OutRunners"),
 ("Sega", "Model 1 / 2 / 3", "Sega", "1992-99", ["sega/model1", "sega/model2", "sega/model3"], "V60 / i960 / PowerPC", "polygons", "68000 + SCSP", N, "-", "Supermodel (GPL-3) for Model 3; MAME for 1 and 2", "Very high; Model 3 via Supermodel: high", "whole cores; Supermodel is the realistic route", "Virtua Racing, Daytona USA, Virtua Fighter 3, Sega Rally"),
 ("Sega", "ST-V", "Sega", "1995-98", ["sega/stv"], "2x SH-2", "Saturn VDP1/VDP2", "SCSP", R, "-", "Ymir (GPL-3), Mednafen (GPL-2)", "High", "a Saturn core, BIOS", "Die Hard Arcade, Radiant Silvergun"),
 ("Sega", "Naomi / Naomi 2 / Atomiswave", "Sega / Sammy", "1998-2005", ["sega/naomi", "sega/dc_atomiswave"], "SH-4", "PowerVR2 (2 of them on Naomi 2)", "AICA", P, "Atomiswave: Metal Slug 6 runs with the real ROMs, through Flycast", "Flycast (GPL-2), already in Zen1", "Low-medium: Flycast does Naomi too", "Naomi sets, BIOS, GD-ROM images, analogue controls", "Marvel vs. Capcom 2, Crazy Taxi, Ikaruga, Dolphin Blue"),
 ("Namco", "System 1 / System 2", "Namco", "1986-93", ["namco/namcos1", "namco/namcos2"], "6809 / 2x 68000", "tiles, sprites, roz", "YM2151 + C140", N, "68000, YM2151", "MAME (BSD)", "Medium-high", "6809, HD63701, C140", "Pac-Mania, Splatterhouse, Assault, Final Lap"),
 ("Namco", "System 21 / 22 / 23", "Namco", "1988-99", ["namco/namcos21", "namco/namcos22", "namco/namcos23"], "68000/68020/MIPS + DSPs", "polygons", "C140/C352", N, "-", "MAME (BSD)", "Very high", "TMS320 DSPs, 3D hardware", "Ridge Racer, Time Crisis, Cyber Commando"),
 ("Namco", "System 11 / 12", "Namco", "1994-99", ["namco/namcos11", "namco/namcos12"], "R3000A (PlayStation)", "PlayStation GPU", "C352", R, "-", "MAME (BSD), DuckStation is not GPL-compatible now", "High", "a PlayStation core", "Tekken 1-3, Soulcalibur"),
 ("Namco", "System 246 / 256", "Namco", "2001-08", ["namco/namcops2"], "Emotion Engine", "Graphics Synthesizer", "SPU2", P, "Super Dragon Ball Z runs with the real files, through Play! (experimental)", "Play! (BSD), already in Zen1", "Low per game that Play! runs", "each game's dongle and disc", "Tekken 5, Soulcalibur II, Time Crisis 3"),
 ("Atari and Midway later", "Atari System 1 / 2, Gauntlet", "Atari", "1984-90", ["atari/atarisy1", "atari/atarisy2", "atari/gauntlet"], "68010 / T-11", "tiles, motion objects", "YM2151, POKEY, TMS5220", N, "68000 core also does the 68010; YM2151", "MAME (BSD)", "Medium", "6502, POKEY, TMS5220, slapstic protection", "Gauntlet, Marble Madness, Paperboy, Road Runner"),
 ("Atari and Midway later", "Atari polygon, GT", "Atari", "1988-95", ["atari/harddriv", "atari/jaguar", "atari/atarigt"], "TMS34010, 68020", "polygons", "DSP", N, "-", "MAME (BSD)", "Very high", "DSPs", "Hard Drivin', Primal Rage"),
 ("Atari and Midway later", "Midway Y / T / Wolf Unit", "Midway", "1988-97", ["williams/midyunit", "williams/midtunit", "williams/midwunit"], "TMS34010", "bitmap, blitter", "6809 + YM2151 / DCS", R, "YM2151, OKI6295", "MAME (BSD)", "High", "TMS34010 core, 6809, ADSP-2105 (DCS)", "Mortal Kombat 1-3, NBA Jam, Smash TV, Terminator 2"),
 ("Atari and Midway later", "Midway Seattle, Vegas; Killer Instinct", "Midway", "1994-2001", ["williams/seattle", "williams/vegas", "rare/kinst"], "MIPS", "3dfx Voodoo / bitmap", "DCS", N, "-", "MAME (BSD)", "Very high (Killer Instinct: high)", "MIPS recompiler, Voodoo", "San Francisco Rush, NFL Blitz, Killer Instinct"),
 ("Other 16-bit and 3D", "Konami 68000 boards", "Konami", "1988-94", ["konami/tmnt", "konami/tmnt2", "konami/simpsons", "konami/xmen", "konami/vendetta"], "68000 / 6809 family", "K052109, K051960, K053245", "K007232, K053260 + YM2151", R, "68000, Z80, YM2151", "MAME (BSD)", "Medium-high, shared by many games", "Konami video and PCM chips", "Turtles in Time, Sunset Riders, The Simpsons, X-Men"),
 ("Other 16-bit and 3D", "Konami later (GX, System 573, Hornet)", "Konami", "1994-2002", ["konami/konamigx", "konami/ksys573", "konami/hornet"], "68020 / PlayStation / PowerPC", "tiles / polygons", "various", N, "-", "MAME (BSD)", "Very high", "whole cores", "Dance Dance Revolution, Silent Scope"),
 ("Other 16-bit and 3D", "Taito F2 / B / Z / X", "Taito", "1987-94", ["taito/taito_f2", "taito/taito_b", "taito/taito_z", "taito/taito_x"], "68000 + Z80", "TC0100SCN family", "YM2610", R, "68000, Z80, YM2610: only the video chips are missing", "MAME (BSD)", "Medium", "Taito tile and sprite chips", "Growl, Final Blow, Night Striker, Chase H.Q."),
 ("Other 16-bit and 3D", "Taito F3", "Taito", "1992-97", ["taito/taito_f3"], "68EC020 + 68000", "4 layers, sprites", "ES5505", N, "68000", "MAME (BSD)", "High", "68020 mode, Ensoniq sound", "Bubble Bobble II, RayForce, Darius Gaiden"),
 ("Other 16-bit and 3D", "Taito Type X", "Taito", "2004-", [], "PC", "PC", "PC", B, "-", "none suitable", "-", "Windows PCs: not something to emulate", "The King of Fighters XIII, Street Fighter IV"),
 ("Other 16-bit and 3D", "Irem M72 / M92", "Irem", "1987-94", ["irem/m72", "irem/m92"], "V30 / V33", "2-3 layers, sprites", "YM2151 + DAC / GA20", R, "Z80, YM2151", "MAME (BSD); ares' V30MZ (ISC) is a start", "Medium", "V30/V33 core, M92 sound encryption", "R-Type, In the Hunt, Undercover Cops, Ninja Baseball Bat Man"),
 ("Other 16-bit and 3D", "Toaplan 1 / 2, Cave", "Toaplan / Cave", "1987-2002", ["toaplan/toaplan1", "toaplan/twincobr", "atlus/cave"], "68000 (+ Z80)", "GP9001 / Cave sprites", "YM3812, YM2151, OKI6295, YMZ280B", R, "68000, YM2151, OKI6295", "MAME (BSD)", "Medium", "GP9001, YM3812 or YMZ280B", "Truxton, Batsugun, DoDonPachi, ESP Ra.De."),
 ("Other 16-bit and 3D", "Data East, Technos 16-bit", "Data East / Technos", "1986-94", ["dataeast/dec0", "dataeast/cninja", "technos/ddragon3"], "68000 / HuC6280", "tiles, sprites", "YM2151, YM2203, OKI6295", R, "Double Dragon 3, The Combatribes and WWF WrestleFest need no new chips", "MAME (BSD)", "Low (Double Dragon 3 board) to medium", "Data East tile chips, HuC6280", "WWF WrestleFest, The Combatribes, Bad Dudes, Caveman Ninja"),
 ("Other 16-bit and 3D", "IGS PGM", "IGS", "1997-2005", ["igs/pgm"], "68000 + Z80 (+ ARM7)", "tiles, sprites", "ICS2115", R, "68000, Z80", "MAME (BSD)", "Medium", "ICS2115, ARM protection chips, its BIOS", "Knights of Valour, DoDonPachi II, Demon Front"),
 ("Other 16-bit and 3D", "Sony ZN, Taito FX-1, other PlayStation boards", "various", "1995-2000", ["sony/zn"], "R3000A", "PlayStation GPU", "SPU + others", R, "-", "MAME (BSD), Mednafen (GPL-2)", "High", "a PlayStation core (also unlocks Namco System 11/12)", "Street Fighter EX, Bloody Roar"),
]


def main(root):
    games, chips = index.main(root, True)
    parents, clones = collections.Counter(), collections.Counter()
    for g in games:
        if g[7]:
            continue
        (clones if g[1] else parents)[g[5]] += 1
    print("# Arcade hardware inventory\n")
    print("Written by `tools/gen_hardware_inventory.py`. Game counts come from MAME's drivers (December 2026); the rest is Zen1's assessment.\n")
    print("| Status | Meaning |\n|---|---|\n| Implemented | The hardware is in Zen1; no real game has been run on it here. |\n"
          "| Verified | Implemented, and at least one real game was run from its own files (scripted runs, not a person playing). |\n"
          "| Partial | Some games or boards of the family run. |\n| Researched | There is a realistic way to do it. |\n"
          "| Not implemented | Nothing yet, and a new CPU core or 3D system is needed. |\n| Blocked | Nothing suitable to build on. |\n")
    for d in sorted({d for r in ROWS for d in r[4]}):
        assert d in chips, d
    section = None
    for r in ROWS:
        sec, name, maker, years, drivers, cpu, gfx, snd, status, now, oss, diff, missing, g = r
        if sec != section:
            section = sec
            print(f"\n## {sec}\n\n| Hardware | Status | CPU | Graphics | Sound | In Zen1 now | Can build on | Difficulty | Missing | Games in MAME | Examples |\n"
                  "|---|---|---|---|---|---|---|---|---|---|---|")
        n = f"{sum(parents[d] for d in drivers)} (+{sum(clones[d] for d in drivers)})" if drivers else "-"
        if n == "0 (+0)":
            n = "none run by MAME yet"
        print(f"| **{name}** ({maker}, {years}) | {status} | {cpu} | {gfx} | {snd} | {now} | {oss} | {diff} | {missing} | {n} | {g} |")
    total = sum(parents.values())
    print(f"\n## What the numbers say\n\nMAME runs {total} different arcade games (not counting {sum(clones.values())} other versions) on {len(parents)} drivers.\n")
    print("Boards ranked for the next updates, by known games per amount of new work:\n")
    print("1. **Konami Time Pilot, Pooyan, Amidar, Turtles**: the sound board Zen1 gained in this update, small video modules.\n"
          "2. **Technos Double Dragon 3 board** (WWF WrestleFest, The Combatribes, Double Dragon 3): every chip is already in Zen1.\n"
          "3. **Capcom 1943, Commando, Gun.Smoke, Black Tiger**: Z80 and YM2203, one video module each.\n"
          "4. **Naomi through Flycast**: the core is already inside Zen1 for Metal Slug 6. Marvel vs. Capcom 2, Crazy Taxi, Ikaruga.\n"
          "5. **Sega System 16** (Golden Axe, Shinobi, Altered Beast): then most of OutRun and After Burner.\n"
          "6. **Konami 68000 boards** (Turtles in Time, Sunset Riders, The Simpsons): shared custom chips, many favourites.\n"
          "7. **A 6809 core**: opens Williams, Konami's 6809 games and Ghosts'n Goblins at once.\n"
          "8. **Midway T-Unit** (Mortal Kombat): two new processors; big, but among the most wanted.")


if __name__ == "__main__":
    main(sys.argv[1])

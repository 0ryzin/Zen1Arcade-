#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes docs/COMPATIBILITY.md from `zen1-engine --list-games`.

Usage: tools/gen_compatibility.py path/to/zen1-engine > docs/COMPATIBILITY.md

The "Tested" column comes from TESTED below and must only be changed after
someone has played that game on Zen1 with a real ROM set.
"""
import json
import subprocess
import sys

# set -> (where it was tested, notes). Empty: no real ROM set has been run.
TESTED = {
    "mslug6": ("Partly: scripted headless run",
               "Experimental. The real Atomiswave set (every file CRC-checked against MAME) with awbios.zip, on "
               "Flycast's core inside Zen1's engine (builds with ZEN1_WITH_ATOMISWAVE): SEGA and ADX logos, Mode "
               "Select, Soldier Select, Mission 1 with enemies and a tank, continue and game over, with sound, in a "
               "12000-frame run and engine runs (sound gaps were not measured properly then: the counter could not see them). Software rendering on 2 CPU cores: up to 40% "
               "of gameplay frames late (the Steam Deck's GPU should do better, untested). Menu text is Japanese "
               "(BIOS region). Not played by a person; not tried on the Steam Deck or the cabinet. See "
               "docs/ATOMISWAVE.md."),
    "mslug4": ("Partly: scripted headless run",
               "Experimental. The real MVS set (NGM-2630, every file CRC-checked against MAME; CMC50 graphics and "
               "Z80, NEO-PCM2 samples) with neogeo.zip: logos, intro, title, attract, coin, start, Soldier Select, "
               "Mission 1 (the city, the motorbike chase, helicopters), continues, game over and a second game; 10 and "
               "15-minute scripted runs without a crash, with sound. Not played by a person; later missions not reached; "
               "not tried on the Steam Deck or the cabinet. See docs/NEOGEO_PROTECTION.md."),
    "mslug5": ("Partly: scripted headless run",
               "Experimental. The real set (NGM-2680, every file CRC-checked against MAME; NEO-PVC program and banks, "
               "CMC50, NEO-PCM2) with neogeo.zip: logo, title, attract demo, coin, start, Mission 1 (canoes, the "
               "waterfall, the boat chase, the temple), 15 minutes without a crash, with sound. Not played by a person; "
               "later missions not reached; not tried on the Steam Deck or the cabinet. See docs/NEOGEO_PROTECTION.md."),
    "mslug3b6": ("Partly: scripted headless run",
                 "Experimental. A bootleg hack of Metal Slug 3 called Metal Slug 6 (the real Metal Slug 6 is an "
                 "Atomiswave game, which Zen1 does not emulate). Needs mslug3.zip for graphics and sound. Title, How to "
                 "Play, and in 15 scripted minutes many stages (desert, warehouse, a boss, snow, ruins, a ship, jungle, "
                 "canyon, underwater) with sound. Not played by a person; not tried on the Steam Deck or the cabinet."),
    "mslug2": ("Partly: scripted headless run",
               "The real set (mslug2, every file CRC-checked against MAME) with the user's Neo Geo BIOS zip, under "
               "other file names (Metal Slug 2.zip, Neo Geo.zip): passes the game's watchdog copy check (it showed the "
               "SNK warning before), attract mode, coins, start, Mission 1, continues, 15 minutes of scripted play "
               "with sound; an old save with the false warning flag is repaired on load. Not played by a person; "
               "not tried on the Steam Deck or the cabinet. See docs/NEOGEO_PROTECTION.md."),
    "superdbz": ("Partly: scripted headless run",
                 "Experimental, Linux builds only (Play!'s PS2 core inside Zen1). With the user's dongle zip and "
                 "db1.chd (both checked against MAME): boot, intro, title, attract, coins, start, World Map and full "
                 "fights to K.O., continue and game over, with sound. Below full speed on software GL (about 22-25 "
                 "frames a second in fights); not tried on a real GPU, the Steam Deck or the cabinet; not played by "
                 "a person. See docs/SYSTEM256.md."),
    "mslug3": ("Partly: scripted headless run",
               "Experimental. The real MVS set (mslug3, revision 2000.4.1, green SMA; every file CRC-checked against "
               "MAME) with neogeo.zip boots, passes the game's watchdog copy check, runs the title and attract mode, "
               "takes a coin and Start, shows Soldier Select and plays Mission 1: shooting, jumping, grenades, enemies, "
               "explosions, a weapon pickup, deaths, continues and game over. 15 minutes of scripted play without a "
               "crash, with sound throughout. Driven by a script, not played by a person; bosses and later missions "
               "not reached; not tried on the Steam Deck or the cabinet. See docs/NEOGEO_PROTECTION.md."),
    "ssf2": ("Partly: scripted headless run",
             "Experimental. The real merged ROM set (every file CRC-checked; identified as ssf2, World 931005) boots, "
             "runs the attract mode, takes a coin and Start, shows the character select, the VS screen and fights; "
             "10 minutes of random play (several stages, rounds, the continue screen, a second character select) "
             "rendered correctly and played sound. The revisions ssf2r1, ssf2u, ssf2a, ssf2ar1, ssf2j, ssf2jr1, "
             "ssf2jr2 and ssf2h reach a fight the same way. Driven by a script, not played by a person; not tried "
             "with a real panel, the Steam Deck or the cabinet. QSound is the built-in approximation. "
             "See docs/CPS2_NOTES.md."),
    "dkong": ("Partly: scripted headless run",
              "Experimental. The real ROM set (CRCs checked) boots, takes a coin, starts, and the game plays: walking, "
              "jumping, a full ladder, barrel death, the stage-clear sequence into the rivets screen (reached by "
              "placing Mario by Pauline) and 100 000 frames of random play without a crash. Driven by a script, "
              "not played by a person; not tried with a real panel, the Steam Deck or the cabinet. Not every screen "
              "(pie factory, elevators, rivets completion) has been played through. Sound: the 8035 and a "
              "behavioural model of the analogue circuits; music and effects matched against an arcade gameplay "
              "recording (scenes correlate at r = 0.85 to 0.98, same pitch and tempo); tone and level fitted to that recording by default (circuit-only voicing via ZEN1_DKONG_CIRCUIT_SOUND=1); "
              "not heard on speakers: see docs/DONKEY_KONG_SOUND.md."),
}

NEW_BOARD = ("New in December 2026 and NOT yet tried with a real ROM set: tested with hand-written programs for both CPUs. "
             "Expect possible faults. The sound filters are not reproduced (a brighter tone than the cabinet's).")
KNOWN = {
    "Namco Galaxian": "Sound is Zen1's own approximation of the discrete sound board.",
    "SNK Neo Geo MVS": "Needs neogeo.zip (any MVS BIOS listed in docs/HARDWARE_RESEARCH.md). "
                       "Calendar chip simplified; no memory card. YM2610 runs at low fidelity "
                       "(native ~55.6 kHz) for speed.",
    "Namco Pac-Man": "",
    "Konami Frogger": NEW_BOARD, "Konami Scramble": NEW_BOARD, "Konami Super Cobra": NEW_BOARD,
    "Capcom CPS-1 (QSound)": "New in December 2026 and NOT yet tried with a real ROM set: tested with hand-written programs, and the "
                             "sound CPU's decryption compared with MAME's. Expect possible faults. Players 1 and 2 only.",
    "Capcom CPS-1": "Clone revisions (regional versions and boards MAME runs on the same hardware) are listed; "
                    "a zip of any of them is identified by its contents.",
    "Capcom CPS-2": "Needs the set's own .key file (in current MAME sets). QSound uses Zen1's own tables unless "
                    "qsound.zip (dl-1425.bin) is in Games or BIOS: without it the sound has no 3D effect. "
                    "Three- and four-player games run with two players. Network (SSF2T link) not emulated.",
    "Nintendo Donkey Kong": "Experimental. Sound is a time-domain model of the board's analogue circuits (docs/DONKEY_KONG_SOUND.md); "
                            "only the US set 1 is listed; the 8257 DMA copies at once instead of stealing bus cycles.",
    "Capcom 1942": "AY-3-8910 sound through ymfm with Zen1's own speaker filter (MAME uses a circuit model).",
}

# Consoles: one row per system. Levels, in order: implemented (the core is
# built into Zen1), recognised (files found and named), loads (the core
# accepts a cartridge and runs it), picture (a program's screen comes out
# right), sound, input (a program reacts to the panel), playable (a game
# played through) and tested on hardware. Evidence: tools/console_smoke.sh
# (screenshots and sound levels in every CI run's console-tests.zip) and
# tests/test_consoles.cpp. Only change a level with evidence.
CONSOLES = [
    # system, files, core, picture, sound, input, playable, notes
    ("Nintendo NES / Famicom", ".nes (iNES), .zip", "QuickNES (Nes_Emu)",
     "Yes: blargg instr_test-v5 shows 'All 16 tests passed'; PeterLemon Hello World",
     "Yes: PeterLemon Twinkle (3 channels)", "Yes: blargg read_joy3 test_buttons accepts A then B",
     "Not verified", "Mappers: the ~70 QuickNES supports (NROM, MMC1-5, VRC2-7, FME-7, Namco 163...). No FDS."),
    ("Super Nintendo / Super Famicom", ".sfc, .smc, .zip", "LakeSnes; ares for cartridges with an enhancement chip",
     "Yes: PeterLemon CPU test ADC all PASS; Hello World; Mode 7 demo. Super FX (ares): PeterLemon GSU line and "
     "filled-polygon demos draw correctly",
     "Yes: PeterLemon SPC700 ItaloTest", "Yes: PeterLemon ControllerLatency reacts to presses",
     "Not verified", "Cartridges whose header declares a coprocessor run on ares: Super FX (verified with test "
                     "ROMs), SA-1, S-DD1, SPC7110, OBC1, S-RTC, DSP-1..4, Cx4, ST010/011/018 (not verified: no free "
                     "test ROM). DSP, Cx4 and ST01x need the user's chip firmware in BIOS/Super Famicom. LakeSnes "
                     "averages hi-res (512-pixel) modes to 256 pixels. Select is not on the panel."),
    ("Nintendo Game Boy", ".gb, .zip", "Gearboy",
     "Yes: blargg cpu_instrs 'Passed all tests'; PeterLemon Hello World", "Yes: PeterLemon Twinkle (4 channels)",
     "Not verified (same panel code as NES)", "Not verified", "Super Game Boy borders off."),
    ("Nintendo Game Boy Color", ".gbc, .cgb, .gb with the colour flag, .zip", "Gearboy",
     "Yes: Zen1's own colour test cartridge (CGB palette RAM, 4 colours)", "Not verified with a colour game",
     "Not verified", "Not verified", ""),
    ("Nintendo Game Boy Advance", ".gba, .zip", "mGBA",
     "Yes: PeterLemon Hello World (colours right)", "Yes: PeterLemon PCM stereo (DMA sound)",
     "Not verified", "Not verified",
     "mGBA's own high-level BIOS (no BIOS file needed); BIOS/Game Boy Advance/gba_bios.bin is used if present. "
     "PeterLemon's BIOS-call tests report FAIL with the high-level BIOS (they check the real BIOS's exact "
     "results and timing). Battery saves in Saves/<id>.sav. Save states (F5/F9)."),
    ("Nintendo 64", ".z64, .n64, .v64, .zip", "ares with paraLLEl-RDP (Vulkan)",
     "Yes (CPU-drawn): PeterLemon Hello World and CPU ADD test (all PASS), booted by Zen1's high-level boot "
     "with no PIF ROM. RDP (3D) output: see CI (Mesa lavapipe)", "Not verified", "Not verified", "Not verified",
     "Needs a Vulkan driver (the Steam Deck has one). No PIF ROM needed: Zen1 boots the cartridge itself "
     "(CIC-6101/6102/6103/6105/7101/7102/7103 seeds); a user pif.ntsc.rom is used if present. Analogue stick "
     "driven at full deflection by the 8-way stick; hold HP for the C buttons. Save states (F5/F9)."),
    ("Sega Master System", ".sms, .zip", "Gearsystem",
     "Yes: PeterLemon Hello World (sprites, flips)", "Yes: PeterLemon SMSAudio (PSG tone)",
     "Yes: SMSAudio menu enabled by the stick, tone held by button 1", "Not verified",
     "FM (YM2413) supported by the core, not yet heard in a test."),
    ("Sega Game Gear", ".gg, .zip", "Gearsystem",
     "Yes: Zen1's own colour test cartridge (12-bit GG palette)",
     "Yes: Zen1's test cartridge plays a PSG tone routed to the left speaker only, and it comes out on the "
     "left only (GG stereo register)", "Not verified", "Not verified", ""),
    ("Sega SG-1000", ".sg, .zip", "Gearsystem", "Yes: Zen1's own test cartridge (TMS9918 backdrop colour)",
     "Yes: the same cartridge's PSG tone", "Yes: its backdrop turns red while button 1 is held", "Not verified", ""),
    ("Sega Mega Drive / Genesis", ".md, .gen, .smd, .bin (in a Mega Drive/Genesis folder), .zip", "clownmdemu",
     "Yes: SGDK samples (Hello World, 3D cube, platformer, XGM player)",
     "Yes: SGDK XGM player music (YM2612 FM)", "Yes: SGDK platformer character moves and jumps with the panel",
     "Not verified", "Six-button pad: X Y Z / A B C. Mode not on the panel. Battery SRAM saves in Saves/<id>.nv "
                     "(checked in CI with a test cartridge). EEPROM saves (a few games) not supported by the core. "
                     "Interleaved .smd dumps are read. No Mega CD."),
    ("Sega 32X", ".32x, .zip", "ares", "Not verified (needs the 32X BIOS, which is not available to the tests)",
     "Not verified", "Not verified", "Not verified",
     "Needs the user's 32X_G_BIOS.BIN, 32X_M_BIOS.BIN and 32X_S_BIOS.BIN in BIOS/Sega 32X; until then the "
     "library lists the game as incomplete and names the files (checked in CI). SH-2 recompiler on."),
    ("PC Engine / TurboGrafx-16", ".pce (HuCards; 512-byte copier headers removed), .zip", "Geargrafx",
     "Yes: dshadoff PCE_Mouse_Test screen", "Yes: PeterLemon PlaySample",
     "Yes: PCE_Mouse_Test shows II, Select and Right pressed (joy 0 = 0026)", "Not verified",
     "SuperGrafx (.sgx) not offered. PeterLemon's VDC demos rely on the VDC timing registers being set "
     "beforehand and show a rolled picture."),
    ("PC Engine CD / TurboGrafx-CD", ".cue, .chd in a folder named PC Engine / PCE / TurboGrafx / TG16", "ares",
     "Not verified (needs a System Card, which is not available to the tests)", "Not verified", "Not verified",
     "Not verified", "Needs the user's System Card (syscard3.pce) in BIOS/PC Engine CD. CD audio and ADPCM are "
     "emulated by ares; backup RAM is saved."),
    ("Atari 2600", ".a26, .zip", "ares",
     "Yes: Zen1's own test cartridge (the TIA palette as colour bars)", "Yes: its steady tone",
     "Yes: the bars change while Fire is held", "Not verified",
     "Joystick, Fire (any of the first two buttons in a row), Select on the third; the player button is the "
     "console's Reset switch. Save states (F5/F9)."),
    ("Atari 7800", ".a78, .zip", "ProSystem",
     "Yes: a 7800basic sample (text); the homebrew Spacewar 7800 shows its own message that it needs the "
     "AstroCart maths unit", "Not verified", "Not verified", "Not verified",
     "BIOS optional (BIOS/Atari 7800/7800 BIOS (U).rom shows the Atari logo). POKEY and BupChip sound are "
     "mixed in for the cartridges that carry them. Save states (F5/F9)."),
    ("Sony PlayStation 2", ".iso (checked: SYSTEM.CNF with BOOT2)", "Play! (the System 256 core; Linux builds)",
     "Yes: Super Dragon Ball Z (Europe, SLES-54161): boot logos, menus, 3D intro movie and battles (Mesa software GL)",
     "Yes: same game, in-game music and effects, in its 50 Hz and 60 Hz modes",
     "Yes: same game, menus, character select and battles driven by the cabinet stick and buttons (scripted)",
     "Partly: Super Dragon Ball Z reaches and plays battles in scripted runs; not yet played by a person, not on "
     "the Steam Deck",
     "Play!'s built-in BIOS: no BIOS file needed. Memory cards in Saves/PS2/MemoryCards. Save states (F5/F9). "
     "Stick = D-pad and left analogue stick. Per-game button layouts and two-button combinations "
     "(docs/PS2.md). Only Super Dragon Ball Z has been tried; other discs may not boot or play."),
]
DETECTED = [
    ("Nintendo Switch", ".nsp, .xci", "Recognised from their headers and names only; nothing is decrypted or run. "
                                      "Switch emulation is not implemented (see docs/SWITCH.md)."),
]


def consoles_section():
    print("## Home consoles and handhelds\n")
    print("Each system is a Zen1 machine module around an open-source core compiled into Zen1")
    print("(see THIRD_PARTY.md); Zen1 never starts another emulator. Cartridge files are found")
    print("anywhere in `Games` by their extension, also inside a `.zip`. Every listed system is")
    print("**implemented**, its files are **recognised** and its core **loads** cartridges")
    print("(tests/test_consoles.cpp runs each core). The columns after that are only Yes with")
    print("evidence from freely available test or homebrew cartridges (tools/console_smoke.sh,")
    print("run in CI; screenshots in each build's `console-tests.zip`), except PlayStation 2, which")
    print("was checked with the user's own Super Dragon Ball Z disc image. No game has been played by a")
    print("person on Zen1's consoles yet, and nothing has been tried on the Steam Deck or the cabinet.\n")
    print("| System | Files | Core | Picture | Sound | Panel input | Playable game | Notes |")
    print("|---|---|---|---|---|---|---|---|")
    for row in CONSOLES:
        print("| " + " | ".join(row) + " |")
    print()
    print("Panel layouts (top row LP MP HP / bottom row LK MK HK; the player button is Start):\n")
    print("| System | Top row | Bottom row |")
    print("|---|---|---|")
    for sys_, top, bottom in (("NES, Game Boy, Game Boy Color", "B, A, Select", "B, A, Select"),
                              ("Master System, Game Gear, SG-1000", "1, 2, -", "1, 2, -"),
                              ("PC Engine", "II, I, Select", "II, I, Select"),
                              ("SNES", "Y, X, L", "B, A, R"),
                              ("Mega Drive, 32X", "X, Y, Z", "A, B, C"),
                              ("Game Boy Advance", "L, R, Select", "B, A, Select"),
                              ("Nintendo 64 (hold HP: stick = C buttons)", "L, R, (C)", "B, A, Z"),
                              ("Atari 2600", "Fire, Fire, Select", "Fire, Fire, Select"),
                              ("Atari 7800", "1, 2, Select", "1, 2, Select"),
                              ("PC Engine CD", "II, I, Select", "II, I, Select"),
                              ("PlayStation 2 (stick = D-pad + left stick, coin = Select; combinations: 2+5 = L1, "
                               "3+6 = L2; Super Dragon Ball Z: 3+6 = L2 only, 1+2 = the game's own throw)",
                               "Square, Triangle, R1", "Cross, Circle, R2")):
        print(f"| {sys_} | {top} | {bottom} |")
    print()
    print("Recognised, not playable (the library shows them with the reason):\n")
    print("| System | Files | Status |")
    print("|---|---|---|")
    for row in DETECTED:
        print("| " + " | ".join(row) + " |")
    print()


def main():
    out = subprocess.run([sys.argv[1], "--list-games"], check=True, capture_output=True, text=True).stdout
    data = json.loads(out)
    games = data["games"] if isinstance(data, dict) else data
    print("# Zen1 Arcade compatibility list\n")
    print("Generated by `tools/gen_compatibility.py` from the engine's own game list.")
    print("**Supported** means the hardware is implemented in Zen1 and the ROM set is")
    print("recognised. It does not mean the game has been played: the **Tested** column")
    print("says No until someone has run that game on Zen1 with a real ROM set.")
    print("The Zen1 project does not distribute ROMs or BIOS files.\n")
    print("Arcade sets are also identified by their contents: a zip whose files belong to")
    print("another revision of a game (another ROM-set version, or a renamed zip) runs as")
    print("that revision, and files shared with a parent set are found in any zip in")
    print("`Games` or `BIOS`.\n")
    systems = {}
    for g in games:
        systems.setdefault(g["system"], []).append(g)
    print("| Hardware | Games | Tested on real ROMs |")
    print("|---|---|---|")
    for s, gs in systems.items():
        t = sum(1 for g in gs if g["set"] in TESTED)
        print(f"| {s} | {len(gs)} | {t} |")
    print()
    for s, gs in systems.items():
        print(f"## {s}\n")
        if KNOWN.get(s):
            print(f"Known issues for all games on this hardware: {KNOWN[s]}\n")
        print("| Title | Set | ROM format | Players | Joystick | Buttons | Supported | Tested | Known issues |")
        print("|---|---|---|---|---|---|---|---|---|")
        for g in sorted(gs, key=lambda g: g["title"].lower()):
            fmt = g["format"]
            if g["parent"]:
                fmt += f" (needs {g['parent']}.zip)"
            buttons = ", ".join(g["buttonNames"]) or str(g["buttons"])
            tested, notes = TESTED.get(g["set"], ("No", ""))
            title = g["title"].replace("|", "/")
            print(f"| {title} ({g['year']}) | {g['set']} | {fmt} | {g['players']} | {g['joystick']} | "
                  f"{buttons} | Yes | {tested} | {notes} |")
        print()
    consoles_section()

main()

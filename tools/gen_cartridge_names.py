#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes apps/frontend/data/cartridge-names.tsv: official cartridge names by CRC32, for every console Zen1 plays.

Source: libretro-database's copies of the No-Intro lists (metadat/no-intro/*.dat).
Usage: gen_cartridge_names.py FOLDER_WITH_THE_DAT_FILES OUT.tsv
"""
import os
import re
import sys

# The names of artwork_id.cpp's datSystemName().
SYSTEMS = {
    "nes": "Nintendo - Nintendo Entertainment System", "snes": "Nintendo - Super Nintendo Entertainment System",
    "gb": "Nintendo - Game Boy", "gbc": "Nintendo - Game Boy Color", "gba": "Nintendo - Game Boy Advance",
    "n64": "Nintendo - Nintendo 64", "sms": "Sega - Master System - Mark III", "gg": "Sega - Game Gear",
    "sg1000": "Sega - SG-1000", "md": "Sega - Mega Drive - Genesis", "32x": "Sega - 32X",
    "pce": "NEC - PC Engine - TurboGrafx 16", "a2600": "Atari - 2600", "a7800": "Atari - 7800",
}


def main():
    folder, out = sys.argv[1:3]
    total = 0
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("# Cartridge names by CRC32, from libretro-database (No-Intro). CC BY-SA 4.0. Written by tools/gen_cartridge_names.py.\n")
        for system, name in SYSTEMS.items():
            text = open(os.path.join(folder, name + ".dat"), encoding="utf-8", errors="replace").read()
            seen = {}
            for block in text.split("\ngame (")[1:]:
                m = re.search(r'name "([^"]*)"', block)
                for crc in re.findall(r" crc ([0-9A-Fa-f]{8})", block):
                    if m:
                        seen.setdefault(crc.lower(), m.group(1))
            f.write(f"@{system}\n")
            for crc in sorted(seen):
                f.write(f"{crc}\t{seen[crc]}\n")
            total += len(seen)
    print(f"{total} cartridges")


if __name__ == "__main__":
    main()

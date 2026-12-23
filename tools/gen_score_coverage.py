#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes docs/HIGH_SCORE_COVERAGE.md: how each arcade set keeps its high scores, and what was checked by playing it.

Usage: gen_score_coverage.py path/to/zen1-engine > docs/HIGH_SCORE_COVERAGE.md
"""
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Played with the real ROMs: score earned, restart, reset (docs/HIGH_SCORES.md).
PLAYED = {"dkong", "ssf2", "mslug", "mslug2", "mslug3", "mslug4", "mslug5", "mslug6"}


def main():
    games = json.loads(subprocess.run([sys.argv[1], "--list-games"], capture_output=True, text=True, check=True).stdout)
    mame = set(re.findall(r'^\s*\{"(\w+)", \d+, \d+\}', open(f"{HERE}/libs/emu/src/hiscore_data.inc").read(), re.M))
    extra, names, rows = {}, [], []
    for line in open(f"{HERE}/libs/emu/src/hiscore_extra.inc"):
        line = line.split(";")[0].strip()
        if line.startswith("@"):
            rows.append(line)
            for n in names:
                extra[n].append(line)
        elif re.match(r"^[\w-]+:$", line):
            if rows:
                names, rows = [], []
            names.append(line[:-1])
            extra[line[:-1]] = []

    def method(g):
        s, board = g["set"], g["system"]
        if s == "superdbz":
            return "excluded (as asked)", "-"
        if board == "Sammy Atomiswave":
            return "battery SRAM of the board", "yes"
        if board == "SNK Neo Geo MVS":
            table = s in mame and "@none" not in extra.get(s, [])
            return "battery RAM of the board" + (" + RAM table (hiscore.dat)" if table else ""), "yes"
        if "@exact" in extra.get(s, []):
            return "RAM table, addresses of a sister revision", "yes, guarded"
        if s in mame:
            return "RAM table (hiscore.dat)", "yes"
        return "none known", "**no**"

    print("# High score coverage, set by set\n")
    print("Written by `tools/gen_score_coverage.py`. \"Played\" and \"Restart\": a score was earned with the real ROMs through the")
    print("controls, the game ranked it itself, and it was in the game's own table after a restart. Everything else is not verified")
    print("with real ROMs. *Guarded*: see `@exact` in HIGH_SCORES.md.\n")
    print("| Game | ROM set | Hardware | Persistence method | Implemented | Played | Restart |\n|---|---|---|---|---|---|---|")
    print("| Pac-Man (NES / Famicom, Namco program) | nes-<CRC32> | Nintendo NES | RAM table (found by Zen1) | yes | yes | yes |")
    for g in sorted(games, key=lambda g: (g["system"], g["parent"] or g["set"], g["set"])):
        how, done = method(g)
        ok = "yes" if g["set"] in PLAYED else "-" if g["set"] == "superdbz" else "no"
        print(f"| {g['title'].replace('|', '/')} | {g['set']} | {g['system']} | {how} | {done} | {ok} | {ok} |")


if __name__ == "__main__":
    main()

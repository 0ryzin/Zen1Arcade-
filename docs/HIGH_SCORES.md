# High scores

Arcade high scores are saved automatically and loaded when the game starts. Nothing has to be saved by hand.

## Where they are

Everything is in `~/Zen1Arcade/Saves/HighScores/`, named after the MAME set (Zen1 identifies a set by the
contents of its ROMs, so renaming or moving a zip, or changing artwork, keeps the same scores).

| Boards | How | File |
|---|---|---|
| Pac-Man, Galaxian, Konami (Frogger, Scramble, Super Cobra), 1942, Donkey Kong, CPS-1, CPS-2 | the score table is read from the game's RAM (MAME's `hiscore.dat` says where) and put back at the next start | `<set>.hi` |
| Neo Geo MVS, CPS-2 and CPS-1 QSound EEPROM | the board's own battery memory, written about every 10 s and on exit | `<set>.nv` |
| Sammy Atomiswave | Flycast's flash and SRAM files, written when the game is left | `Atomiswave/` |
| Namco System 256 | Play!'s backup RAM, written by the game at once | `System256/arcadesaves/` |

Console games keep their scores inside their own save games (`Saves/`), which the resets never touch.

## When a score is recorded

A `.hi` file appears only after a coin or start was pressed **and** the table changed. It is written while the
game runs (a second after a new score settles, at least every 5 seconds while it keeps changing) and on exit.
Files are written beside the old one and renamed over it, so a power cut leaves one or the other. A damaged
file is renamed to `.damaged` and the game starts from its own table.

## A clean start

The high scores folder starts empty. Arcade memory saved by earlier versions (`Saves/<set>.nv`,
`Saves/Atomiswave/`, `Saves/System256/`) is **not read**. It is left on disk and can be deleted. Because Neo Geo
and CPS operator settings live in the same memory, those start from their defaults once.

Arcade games ship with factory score tables in their ROMs (Donkey Kong's 7650, Metal Slug's "BEST TANK BUSTERS").
Those are the game's genuine starting state, not data from an earlier machine, and Zen1 leaves them as they are.

## Reset

- One game: Setup > Buttons for *game* > **High Scores > Reset High Scores**.
- All games: Setup > **High Scores > Reset All High Scores**.

Both ask first, with Cancel selected. A reset removes that board's memory too where the board keeps scores in it.

## Limits

- No `hiscore.dat` entry, so CPS scores are not kept: sf2ceec, sf2cebltw, sf2reda, ffightae, striderjr, cawingjr,
  nemoja, 3wondersbi (CPS-1); ssf2h, ssf2th, dstlkb, ringdest, ringdesta, ringdesth, ringdestb, ringdstd, smbomb,
  smbombr1, armwarb, xmvsfur2, xmvsfjr3, xmvsfjr4, sfa3us, hsf2j1, hsf2j2, progearu (CPS-2); froggereb.
- Atomiswave flash is written only when the game is left: a crash or power cut during play loses that session's.
- A Neo Geo game that itself does not keep its ranking in backup RAM, and has no `hiscore.dat` entry, forgets it as
  it did on the real cabinet. This has not been checked game by game.

## Checked with real ROMs

| Game | Result |
|---|---|
| Donkey Kong | new score ranked by the game, saved, shown in the table after a restart; reset returns the factory table |
| Super Street Fighter II | the same, including the score at the top of the screen; reset returns 50000 |
| Metal Slug | a ranking in the saved backup RAM is shown by the game after a restart; a score earned in play was not high enough to enter it |
| Metal Slug 6, Super Dragon Ball Z | the memory files are written in the new folder and removed by a reset; scores earned in play not checked |

For Donkey Kong and Street Fighter the test raised the score in memory during play (scripted play cannot reach a
table score); the game then did its own ranking. Pac-Man, Galaxian, the Konami boards, 1942 and CPS-1 are checked
only by tests (every table address is memory on its board). Nothing has been checked on a Steam Deck or cabinet.

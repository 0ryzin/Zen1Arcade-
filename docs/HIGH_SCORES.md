# High scores

High scores are saved by themselves and put back into the game's own memory when it starts, so the game's own
high score screen shows them. There is no Zen1 leaderboard. `HIGH_SCORE_COVERAGE.md` lists every set.

## Where they are

`~/Zen1Arcade/Saves/HighScores/` (Windows: `Zen1Arcade\Saves\HighScores` in the user's folder), outside the AppImage:
replacing or deleting the AppImage, or adding Zen1 to Steam again, does not touch it. Files are named after the
MAME set, which Zen1 finds from the contents of the ROMs, or `<system>-<CRC32>` for a cartridge, so renaming or
moving a ROM, collections and artwork change nothing.

| Machines | How | Files |
|---|---|---|
| Pac-Man, Galaxian, Konami, 1942, Donkey Kong, CPS-1, CPS-2, NES Pac-Man | the score table in the machine's RAM is saved, and written back when the game has set its own up | `<set>.hi` (`.bak`: the one before), `<set>.factory`: the table as the game sets it up |
| Neo Geo MVS | the board's battery RAM | `<set>.nv`, `<set>.clean`: the game's score block as first set up |
| CPS-1 QSound, CPS-2 | operator settings only: the board's EEPROM | `<set>.nv` |
| Sammy Atomiswave (Metal Slug 6) | the board's battery SRAM | `Atomiswave/` |

Super Dragon Ball Z is left out on purpose; its own backup RAM is in `Saves/System256/` and no reset touches it.

## Putting a table back

The game must have set its table up first: writing earlier is overwritten, or upsets the game's memory test.

- `hiscore.dat` gives the first and last byte each part of the table has at that moment.
- Zen1 also keeps the whole factory table of every game it has run. When it appears byte for byte, the saved table
  goes back in that same frame, before the game draws its first ranking screen.
- If it differs, the check bytes must agree and the table must have been still for 5 seconds. Tables that are all one
  value (Pac-Man without a score) wait half a second, since RAM looks like that during a memory test too.
- For revisions `hiscore.dat` does not list, Zen1 borrows a sister revision's addresses, marked `@exact`: there only
  the byte-for-byte match counts, so a wrong guess writes nothing into the game.
- If the game restarts itself in the middle of a session, the table goes back; the factory one is never saved over it.

Saving: a second after a new score settles, at most every 5 seconds, beside the game so a slow SD card is not felt,
and when the game is left. Battery memory is written every 10 seconds while it changes. Files are written beside the
old one and renamed over it. A damaged file is set aside (`.damaged`) and the `.bak` used. A file says which memory
it holds, so a later Zen1 with a different definition of a game converts it.

## A clean start

Games have factory scores in their ROMs. Where Zen1 knows which bytes are scores, a game that nobody has played
shows zeros: Donkey Kong, NES Pac-Man, Metal Slug 1 to 6, and CPS games with Street Fighter II's kind of table
(recognised by its structure: every byte must agree). Pac-Man has none anyway. Other games show the scores their
makers put in; those are not from an earlier machine.

Files of the first build with high scores (23 December 2026) hold factory scores: they are set aside once as
`.previous` and the game starts clean, with its operator settings. Older battery memory (`Saves/<set>.nv`) gives its
operator settings, not its scores.

## Reset

- One game: Setup > Buttons for *game* > **High Scores > Reset High Scores**.
- All games: Setup > **High Scores > Reset All High Scores**.

Both ask first, with Cancel selected, and clear scores only:

- RAM tables: the `.hi` goes.
- Neo Geo: the game's own 4 KB block (0x320 in the backup RAM) is replaced by the clean one. Coinage, soft DIPs and
  book-keeping are elsewhere in it and stay. If there is no clean one yet, the next start makes it (`<set>.reset`).
- Metal Slug 6: rankings and chart are cleared in both banks, with new checksums, and only if every checksum agreed.
- CPS EEPROM: not touched.

## Adding a game without a new Zen1

Put a file in MAME's `hiscore.dat` format at `~/Zen1Arcade/Configurations/hiscore.dat`. It comes before the built-in
definitions, needs a machine Zen1 emulates, and also works for NES cartridges (`nes-<CRC32 without header>:`).
Numbers are hexadecimal. Zen1 adds: `@as,SET` (addresses of another set), `@exact`, `@zero,ADDRESS,LENGTH` (score
digits, zeroed for a clean start), `@none`.

NES Pac-Man is recognised by its program (the string it leaves in RAM to know a warm start), not only by the
checksum of one dump, so another release or dump keeps scores too, under its own checksum. Only the USA Namco
release has been played; the others are untested.

## Checked with real ROMs

Played with controller input only: a score earned, ranked by the game itself, still in the game's table after a
restart, gone after a reset and another restart, operator settings kept.

| Game | Score earned | Restart | Reset |
|---|---|---|---|
| Donkey Kong | 300, name entered | yes, on the first screen and as HIGH SCORE | five zeros |
| Super Street Fighter II | 5,900 | yes | zeros |
| Metal Slug / 2 / 3 / 4 / 5 | 5,700 / 9,720 / 12,510 / 3,320 / 2,300 | yes | ten zeros |
| Metal Slug 6 | 10,900 | yes | twenty zeros |
| Pac-Man (NES) | 1,030 | yes | 0 |

Not checked with real ROMs: every other set. For those there is the mechanism, and a test that every table address is
memory on its board; that is not proof. Nothing has been checked on a Steam Deck, a cabinet or Windows.

## Limits

- Ring of Destruction / Super Muscle Bomber (7 sets): no table address is known; scores are not kept.
- A Neo Geo game that does not put its ranking in battery RAM forgets it, as on the real board.
- Scores of 0 can be entered in an empty table: Donkey Kong asks for a name even then.

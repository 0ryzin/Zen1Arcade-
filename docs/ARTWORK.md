# Game artwork and logos

Zen1 finds every game's artwork by itself, keeps it, and never downloads the same picture twice.
Nothing has to be done by hand for a new game: anything the library recognises gets the same
treatment.

## How a game is identified

| Game | Identified by | Pictures from |
| --- | --- | --- |
| Arcade (MAME set) | its set name, from the ROM contents (renamed zips are found by CRC) | ArcadeItalia (MAME media): flyer, title, in-game, **marquee (the game's logo artwork)** |
| Console cartridge | its CRC32, with and without an iNES or copier header, looked up in the No-Intro list for its system (libretro-database). This gives the official name, e.g. "Super Mario World (USA)", whatever the file is called | libretro-thumbnails: box art, title, snap, **Named_Logos (the official logo)** |
| PlayStation 2 disc | its serial, from SYSTEM.CNF | libretro-thumbnails, by the disc's name |

The No-Intro list for a system is downloaded once, the first time a game of that system appears, to
`Metadata/no-intro/<system>.dat`, and refreshed after 90 days. Without it, or offline, the file's own
name is used as before.

## Where it is kept

- `Artwork/downloaded/<kind>/<key>.png`: the pictures (`flyers`, `titles`, `ingames`, `logos`). An empty
  file means "not found": Zen1 looks again after 30 days.
- `Metadata/artwork-registry.toml`: the name each game was identified as (`[names]`) and any
  correction (`[override]`), by key.
- `<key>` is the game's content key, the same one its control profile uses: the MAME set name, the
  system and cartridge CRC (`snes-b19ed489`), or `ps2-<serial>`. Renaming or moving a ROM, rescanning
  and updating Zen1 keep a game's artwork. Artwork saved under the older set-id names is still found.

## Choosing and correcting

- SETUP > LIBRARY > **Game card picture**: *box art / flyer* (as before) or *official logo* (the
  logo first, when there is one).
- SETUP > **Next artwork for <game>**: steps through every picture found for the game; the choice
  is kept.
- SETUP > **Choose my own artwork for <game>**: your own image always wins, and is kept for good.
- SETUP > **Look online again for <game>**: forgets what was found for that game (and the name it was
  identified as) and looks again. **Back to automatic artwork** removes your own choice.
- `Metadata/artwork-registry.toml`, `[override]`: `snes-b19ed489 = "Super Mario World (USA)"` names a game
  by hand. That name is then used for every download.

A game with no picture anywhere shows Zen1's own marquee with its title. Zen1 never shows a picture
it is not sure belongs to the game.

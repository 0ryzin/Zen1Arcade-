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

The names of 33,882 cartridges are built into Zen1 (`tools/gen_cartridge_names.py`), so a cartridge is named at once,
without a connection, and that name is also its title ("pacman.nes" is Pac-Man; "Pac-Man (NES)" when the arcade game is
there too). Before, this needed a 3 MB list from the internet first; if that failed, the picture was looked for under
the file's own name and not found. Pac-Man was the only cartridge in a library of arcade games.

For a cartridge that is not in the built-in names, the No-Intro list for its system is downloaded once to
`Metadata/no-intro/<system>.dat`, and refreshed after 90 days. Without it, or offline, the file's own
name is used as before.

## Where it is kept

- `Artwork/downloaded/<kind>/<key>.png`: the pictures (`flyers`, `titles`, `ingames`, `logos`). Only complete
  images are saved here; a picture that is there and complete is never downloaded again.
- `Metadata/artwork-ledger.tsv`: what was looked for and did not arrive, why, and when to look again (see below).
  Older versions marked "not found" with an empty file; those are converted into ledger entries on first start.
- `Artwork/.thumbnails/`: card-size copies of the pictures, decoded once (a cache: safe to delete, rebuilt).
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

## Downloading (how it works, and what it says)

Zen1 asks several providers in turn for each picture, and one failure never ends the run:

| Games | 1st choice | then |
|---|---|---|
| Consoles | libretro-thumbnails on raw.githubusercontent.com, by official name | the same pictures from thumbnails.libretro.com; other regions/revisions of the same title |
| Arcade | libretro-thumbnails "MAME", by a built-in list of its real file names (`tools/gen_arcade_art.py`: every arcade game Zen1 runs) | ArcadeItalia, by MAME set (marquee = logo); libretro-thumbnails by title |

Why the list: names cannot be guessed. Pac-Man's cabinet logo is filed under "Pac-Man (Coleco, rev. 29)", so asking for
"Pac-Man" or "Pac-Man (Midway)" always answered "not found". When the list changes, pictures that were not found are looked for again.

- libretro-thumbnails stores duplicate regional files as git symlinks, and the file server then returns the
  *name of the real file* as text. Zen1 follows that (up to 3 hops, same server only). Earlier versions took it for
  "not found" and never looked again.
- Every answer is told apart and logged (`Logs`, lines starting `artwork:` with provider, game, URL and reason):
  found; no such picture (HTTP 404); provider refused or failing (403, 5xx); rate limited (429); no connection;
  secure connection (TLS) failed; timed out; not a usable image; could not save. Setup's status line says which
  ("Secure connection failed (TLS) for 12", "Artwork provider unavailable (...)", "No matching artwork found for 3",
  "Artwork already available locally (40 pictures)") instead of a blanket "offline".
- A provider that fails 3 times in a row is left out for the rest of that run (and not hammered); the next
  provider is used. If no provider can be reached at all the run stops early and tries again later.
- A saved picture must be a complete PNG/JPEG/WebP that Qt can read; an HTML page or a half-sent file is refused.
- What did not arrive is kept in the ledger: "no such picture" is checked again after 7, then 14, then 30 days;
  network, TLS, timeout and provider problems after 5 minutes, growing to at most 6 hours (and Zen1 retries by
  itself, no restart needed). **Download Missing Artwork Now** looks again at everything that is missing right away.
- A picture that was saved is never removed because a provider is down, and is shown without any network.

## Keeping the grid's pictures

The grid shows `image://art/...` pictures from a cache with a memory budget (`artwork.cache_mb`, default 160) and
the thumbnail folder. A picture decoded once comes back from memory, or from the thumbnail folder, never from the
big original or the internet. Opening and closing a collection rebuilds the grid's cards, but their pictures are
already in the cache, so the cards show at once (a card whose picture is in memory loads it synchronously). The
earlier behaviour: Qt's own image cache keeps only a few unreferenced pictures, so after a collection round trip the
cards decoded big PNGs again, one by one, with the generated placeholder showing meanwhile.
A file that cannot be decoded is removed (downloaded ones only) and fetched again on the ledger's schedule.

## Checks

- `tests/test_artwork_fetch.cpp`: answers, image validation, symlink text, name variants, ledger.
- `zen1_artwork_fetch_test` (build server): the downloader against `tools/art_mock_server.py` (found, redirect,
  symlink, 404, 500, 403, 429, HTML, truncated, slow, refused, untrusted TLS certificate), then against the real
  providers.
- `zen1-arcade --nav-selftest N`: opens and closes a collection N times and counts pictures missing one frame later
  and decodes.
- `zen1-arcade --tls-check`: whether this build can make https connections (the AppImage bundles OpenSSL).

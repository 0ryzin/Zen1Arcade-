# Game collections

Make a folder inside `Games`, put games in it, and it shows up in the library as one tile.

```text
~/Zen1Arcade/Games/
├── Street Fighter Collection/      -> a collection tile
│   ├── sf2.zip
│   └── ssf2.zip
├── Metal Slug Collection/          -> a collection tile
│   └── Metal Slug 3.zip            (any file name: games are identified by their contents)
├── pacman.zip                      -> a game tile, as before
└── neogeo.zip                      -> BIOS, never shown
```

## Rules

* Only folders directly inside `Games` are collections. Folders inside a collection are part of it (their
  games are in the collection), they are not collections of their own.
* A folder becomes a collection when it holds at least one game Zen1 recognises (runnable or listed as
  not supported). Empty folders, and folders with only unknown files, make no tile; their files are shown as
  they were before.
* A folder named after the one game in it (`Games/sf2/sf2.zip`, or `Games/superdbz/db1.chd` next to
  `superdbz.zip`) is the usual MAME layout for one game, not a collection.
* `BIOS` folders and hidden folders (names starting with `.`) are never collections.
* The folder is the only record. Nothing is registered or stored: rename the folder and the tile is renamed,
  delete it and the tile goes, move a game out and it is a loose game again.

## What a collection never changes

A game in a collection is found, identified and started exactly as before: by its own file (`zip` in the
scan), its set name, its hardware, its BIOS and its parent set. The collection name is not used for any of
that. BIOS sets (`neogeo.zip`, `qsound.zip`...) may be anywhere in `Games`, in `BIOS`, or in a collection.

## In the library

* The tile shows a collage of up to four of its games' artwork (games with artwork first), with the folder name
  and the number of games. A game without artwork appears as Zen1's own generated marquee. Panels: one game
  fills the tile, two share it side by side, three are one tall and two small, four are a 2 x 2 grid. Pictures
  keep their shape (no stretching).
* LP or the 1P button opens a collection (it never starts a game). The header shows `> NAME   LK: BACK`.
* Games inside are shown, chosen and started as anywhere else.
* LK (Escape or Backspace on a keyboard) goes back to the main library, on the collection's tile, at the same
  scroll position.
* If Zen1 is closed with a game in a collection selected, it starts on that collection's tile.

## Updates and caching

* The engine's scan (`zen1-engine --scan`) reports each game's `collection` and the list of `collections`.
* The frontend watches `Games` and each folder directly in it; a change rescans after 2.5 s (never while a
  game is running). New folders are watched from the next scan. Changes deeper inside a collection's own
  subfolders are seen at the next rescan or restart.
* Collages are saved in `Artwork/collections/` under a name (`collections::collageKey`, tested) made from the collection's name and, for each
  pictured game, its set, title and artwork file (path, size and time). Changing a game's artwork, or the
  games in the folder, gives a new name and a new collage; collages nothing uses any more are deleted.
  Entering or leaving a collection redraws nothing and rescans nothing.

## Code

* `libs/common/include/zen1/collections.hpp`: folder rules, collage layout, which games are pictured.
* `apps/engine/library_scan.cpp`: the scan's `collection` fields.
* `apps/frontend/backend.cpp`: `libraryItems`, `enterCollection`, `leaveCollection`, `collageFor`.
* `apps/frontend/qml/Library.qml`, `GameCard.qml`, `InfoPanel.qml`: the views.
* Tests: `tests/test_collections.cpp`; the build server also screenshots both views and starts games from
  inside a collection folder.

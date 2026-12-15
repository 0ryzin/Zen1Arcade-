# Zen1 Arcade — Controls

Status: **proposed.** Not implemented or tested.

## The cabinet layout

Each player has exactly this, and Zen1 stores it as the **logical cabinet layout**:

| Control | Player 1 | Player 2 |
| --- | --- | --- |
| 8-way stick | Up, Down, Left, Right (diagonals are two directions at once) | same |
| Top row | Light Punch · Medium Punch · Heavy Punch | same |
| Bottom row | Light Kick · Medium Kick · Heavy Kick | same |
| Player button (7th) | **P1** — starts a one-player game | **P2** — starts/joins a two-player game |

The player buttons are **not** action buttons. They map to each game's
*Start* input for that player, never to a punch or kick.

### The 1P / 2P buttons

Each dedicated player button has three gestures (`libs/input` `ButtonGesture`,
unit-tested). They work the same in the menus and in every game, and they
never reach the game as a gameplay button:

| Gesture | 1P | 2P |
| --- | --- | --- |
| Single press | Coin + Start for Player 1 | Coin + Start for Player 2 |
| Double press (second press within 0.35 s) | Volume down: 100 → 50 → 0 % (stays at 0) | Volume up: 0 → 50 → 100 % (stays at 100) |
| Hold 5 s (progress bar) | End the game, back to the library | Restart the game |

- A single press is only acted on once the double-press window has passed
  (about a third of a second), so a double press never inserts a coin.
- A hold released before 5 s does nothing; a long hold never changes the
  volume; the second press of a double press never becomes a hold.
- Switch bounce shorter than 25 ms is ignored.
- Hold **1P + 2P together for 3 s** in the menus to leave Zen1 Arcade.

The volume has exactly three levels (0 % muted, 50 % low, 100 % full). It
applies to the game sound, the menu music and the menu sounds, is saved in
`Configurations/settings.toml` (`audio.volume`) and shows a large
"VOLUME 50%" panel for two seconds.

### Console games

Console pads are laid on the same panel. The bottom row carries a pad's main
buttons; on two- and three-button pads the top row repeats them, so either
row works. The player button is the pad's Start (Run on PC Engine, Pause on
Master System); a single press reaches the game as Start, double presses
and 5-second holds keep their usual meaning and never reach the game.

| System | Top row (LP MP HP) | Bottom row (LK MK HK) |
| --- | --- | --- |
| NES, Game Boy, Game Boy Color | B, A, Select | B, A, Select |
| Master System, Game Gear, SG-1000 | 1, 2, - | 1, 2, - |
| PC Engine | II, I, Select | II, I, Select |
| SNES | Y, X, L | B, A, R |
| Mega Drive (six-button pad) | X, Y, Z | A, B, C |

Not on the panel: SNES Select and the Mega Drive Mode button. Game Boy,
Game Gear and other handhelds are one-player.

## Identifying Player 1 and Player 2

Rule: **never assign players by detection order.** Assignment uses, in order:

1. **A saved binding** for that exact device: physical connection path
   (`/dev/input/by-path/…`, stable while the panel stays in the same dock
   port), USB vendor/product ID, and serial number when the device has one.
2. **The device name.** If a device's name is "Player 1" or "Player 2", it
   is assigned automatically.
3. **The assignment wizard**: "Press any button on Player 1's panel", then
   Player 2's. Shown only when 1 and 2 cannot settle it.

### About the names "Player 1" and "Player 2"

There are two places a name can live, and Phase 2 will find out which one
yours are in:

- **Linux's own device name** comes from the USB device itself. Zen1 can
  always read it. If your panels report "Player 1"/"Player 2" here, step 2
  above works directly.
- **A name given in Steam's controller settings** is stored by Steam in its
  own configuration files, not in Linux. Linux and other programs still see
  the USB name (often something like "DragonRise Inc. Generic USB
  Joystick"). Zen1 will try to read Steam's stored names (read-only) and
  match them to devices by vendor/product ID and serial. If that is not
  reliable, the saved binding from step 1 does the job instead.

Phase 2 ships a diagnostic screen (and `zen1-arcade --list-input-devices`)
that shows, for each connected device: name, vendor/product ID, serial,
connection path, and whether it is a Steam virtual device.

### Steam's virtual controllers

In Desktop Mode Steam can expose a *virtual* gamepad for physical
controllers. Zen1 reads the physical devices and ignores Steam's virtual
ones, so no input is doubled or swapped. Verified on the Deck in Phase 2.

### Reconnecting

- A bound panel that disconnects pauses that player and shows
  "Player 2 controller disconnected". When it comes back on the same port
  (or with the same identity), the binding is restored automatically.
- A new, unknown device is never assigned automatically during a game.
- Player 1 never drives Player 2's inputs or the reverse; each binding
  belongs to one player only.

Panels plugged in, or unplugged, while the library is open are picked up
within about two seconds; no restart is needed. During a game the engine
follows plug and unplug itself.

## Menus

- Either panel's stick moves through the menus; Light Punch chooses and
  Light Kick goes back. Player 2's other gameplay buttons (and Player 1's on
  the player screens) do nothing in the menus.
- With no Player 1 panel assigned, the Steam Deck's own controls drive the (A choose, B back, Start = 1P, View = 2P)
  menus (they are never a player).
- Duplicate presses (Steam mirroring a press as a virtual pad as well) are
  dropped within 35 ms; a held direction repeats after 380 ms, then every
  110 ms.

### Choosing a player (Controllers > Choose from detected list)

PLAYER 1 / PLAYER 2 / BOTH PLAYERS / CANCEL. Either stick (left/right), the
Deck's LT/RT (LB/RB) or the arrow keys move the highlight; it steps at most
every 250 ms and stops at the ends, so holding a direction does not race
across. Player 1's own button picks Player 1 and Player 2's own button picks
Player 2: the highlight jumps the moment the button goes down and the choice
is made when it is known to be a single press (a double press is the volume
control). Light Punch confirms the highlighted entry, Light Kick cancels.
Keys 1 and 2 on a keyboard act as the two player buttons.

### INSERT COIN

The prompt blinks on its own timer (0.64 s on, 0.36 s off) for as long as the
screen idles; it needs no controller and no sound. Any panel's button (or the
Deck, or the keyboard) drops the coin. Interface sounds are synthesised by
Zen1 (no sample files), play on a worker thread, and have their own switch
and volume under Settings: "Menu sounds", "Menu sound volume", "Insert Coin
sounds". Music and game audio are separate.

## Control screens (SETUP > Controllers)

- **Choose from detected list**: every controller Linux reports, with its
  name, USB vendor:product, serial number (or "no serial"), button/axis
  count and port. Pick one and assign it to **Player 1**, **Player 2** or
  **both** (for a single encoder board wired to both panels; then each
  player has its own button layout on that board).
- **Assign by pressing**, **Swap**, **Unassign** (an unassigned player stays
  unassigned even if the panel's name says "Player 1"), **Detect again**.
  Assignments are found again after a reboot by USB port, then serial
  number, then model, never by detection order.
- **Player 1 / Player 2 buttons**: one row per action (up, down, left,
  right, buttons 1-6, coin, start, the player button, volume down/up, exit
  game, restart game) showing the current input. Choose a row and press
  the new button, stick direction, hat or axis; the detected input is shown
  straight away. If it is already used, Zen1 says for what and asks for a
  second press to confirm. MP clears a row. Also: quick setup (six buttons
  and the player button in order), reset to defaults, swap the two layouts.
  Cancel with Esc or by holding B on the Steam Deck for 1.5 s. With no
  press at all it stops after 60 s and says so.
- **Assign by pressing** listens only to arcade panels and game
  controllers, and lists them on screen. The Steam Deck's own controls and
  Steam's virtual controllers are never assigned. In Game Mode Steam
  mirrors every controller as a virtual one, so a press also arrives there;
  that no longer cancels the assignment (it did before 0.6.1, which is why
  assigning said "Cancelled"). If a press reaches only Steam's virtual
  controller, Zen1 says so: Steam Input is then hiding the real device
  (in Steam: Zen1 Arcade > Controller settings > Disable Steam Input). If
  no panel is connected, or Zen1 may not read it, it says that at once.
- System functions (player button, volume, exit, restart) are never sent
  to the game, even if the same button is also mapped as a gameplay button.
- **Calibrate** each stick, **Controller test** (live), **Reset all**.

Everything is saved in `Configurations/controls.toml`
(`[player1]`, `[player1_map]`, ...). Files from 0.3/0.4 are still read.

Controls are entirely Zen1's own system; no other emulator's controller
settings are involved.

## Controls for one game

SETUP > **Buttons for <game>** (the game selected in the library) lists that game's own actions:
Metal Slug's Shoot, Jump and Grenade, or Super Mario World's Y, X, L, B, A and R. For each one it
shows which cabinet button presses it (BUTTON 1 (LP) ... BUTTON 6 (HK)) and an optional keyboard key.

- **LP / 1P:** press the button you want for that action on Player 1's or Player 2's panel or
  controller, or press a keyboard key. Zen1 waits and says so. Esc, or holding B on the Steam Deck,
  cancels without changing anything.
- **Left / right:** moves the action to the next button without pressing anything. This works on
  the Steam Deck too, whose own controls are never treated as an arcade player.
- **MP:** removes the action's keyboard key.
- **Reset <game> to default controls:** that game only.

A button that another action already uses is swapped with it, so no action is left without a
button and no button presses two actions. A keyboard key moves the same way. Zen1's own keys
(Esc, F5, F9, Enter, 1, 2) cannot be used. The stick always drives the directions, and keys can be
added for them.

The change applies to both players and to every input that drives a cabinet button: the arcade
panel, a USB controller, the Steam Deck and the keyboard's A S D / Z X C. Which physical button is
"BUTTON 1" for each player is still set under Controllers, and does not change per game.

Profiles are saved straight away in `Configurations/controls/<key>.toml`, one file per game. The key
follows the game itself, not its file name:

| Game | Key |
| --- | --- |
| Arcade set | the MAME set name (`mslug4`) |
| Console cartridge | system + CRC32 of the cartridge, also inside a zip (`snes-b19ed489`) |
| PlayStation 2 disc | `ps2-` + its serial (`ps2-sles-54161`) |

So renaming or moving the file, rescanning the library and updating Zen1 keep the profile. A game
with no file uses its default controls.

R"DAT(
; SPDX-License-Identifier: GPL-3.0-or-later
; Zen1's additions to MAME's hiscore.dat, in the same format (docs/HIGH_SCORES.md), plus three lines of its own:
;   @as,SET          the addresses of another set
;   @exact           the addresses are another revision's: only ever restored over the exact factory table seen before
;   @zero,ADDR,LEN   score digits: 0 for a clean start (hexadecimal, like the rest)

; ---- Console cartridges: <system>-<CRC32 of the ROM without its header>

; Namco's Pac-Man, every release (nes-namco-pacman: found in the program; nes-9e4e9cc2 is Pac-Man (USA) (Namco)).
; $52: "HIROKI AOYAGI", AA 55, which the game itself checks before it trusts the high score
; behind it: six digits at $61, lowest (tens) first.
nes-namco-pacman:
nes-9e4e9cc2:
@:maincpu,program,52,15,48,00
@zero,61,6

; ---- Clean starts for tables in MAME's file

; Donkey Kong: five records of 34 bytes: six digits as tiles, then the score in BCD. Then the high score, and its
; six digits on the screen.
dkong:
@zero,6107,6
@zero,611c,3
@zero,6129,6
@zero,613e,3
@zero,614b,6
@zero,6160,3
@zero,616d,6
@zero,6182,3
@zero,618f,6
@zero,61a4,3
@zero,60b8,3
@zero,7641,1
@zero,7621,1
@zero,7601,1
@zero,75e1,1
@zero,75c1,1
@zero,75a1,1

; ---- Revisions MAME's file does not list

sf2ceec:
sf2cebltw:
@as,sf2ce
@exact
sf2reda:
@as,sf2red
@exact
ffightae:
@as,ffight
@exact
striderjr:
@as,strider
@exact
cawingjr:
@as,cawingj
@exact
nemoja:
@as,nemoj
@exact
3wondersbi:
@as,3wonders
@exact
ssf2h:
@as,ssf2
@exact
ssf2th:
@as,ssf2t
@exact
dstlkb:
@as,dstlk
@exact
armwarb:
@as,armwar
@exact
xmvsfur2:
xmvsfjr3:
xmvsfjr4:
@as,xmvsf
@exact
hsf2j1:
hsf2j2:
@as,hsf2j
@exact
progearu:
@as,progear
@exact
froggereb:
@as,frogger
@exact
; mame2003-plus lists this one eight bytes below the other revisions.
sfa3us:
@:maincpu,program,ff23b6,ae0,00,05
@exact

; ---- Metal Slug 2 keeps its ranking in the Neo Geo's own battery memory (checked): MAME's entry is not used.
mslug2:
@none
)DAT"

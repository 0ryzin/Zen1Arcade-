# CPS-2 notes

## Program decryption: what the CPU sees

CPS-2 boards decrypt the program ROM on the way to the 68000. Zen1 keeps the ROM as stored
(`mainRom_`) and a decrypted copy (`decrypted_`, built from the set's `.key` with MAME's
algorithm, restricted to the key's address range).

The 68000's function code decides which copy a read sees (`machines/cps1/cps1_cpu.hpp`):

* **Program space** (instruction words, immediates, and PC-relative data such as jump tables and
  lookup tables): the decrypted copy. This applies to byte reads as well as word reads.
* **Data space**: the ROM as stored.

### Bug fixed: PC-relative byte reads

Only word reads used the decrypted copy. A byte read in program space (`move.b (d16,PC),Dn`)
returned the encrypted ROM byte. Super Street Fighter II reads its character-select cursor map
that way (`move.b ($10,PC,D0.w),D3` / `move.b ($16,PC,D3.w),($391,A4)`); the wrong bytes put a
wild value into the cursor variable, the screen routine then used it as a table index and ran
away, and the character-select screen broke up. Found by tracing from the corrupted frames:
the runaway drawing loop at `$5074`, the bad block size and pointer that fed it, the wild
cursor byte at `$ff875f`, and the write to it at `$d22a`.

Regression tests: a synthetic one in `tests/test_cps2.cpp` (a program whose table has different
bytes in the two views) and an optional real-ROM one (`ZEN1_CPS2_ROMS`, folder holding `ssf2.zip`).

## ROM sets

`ssf2.zip` as commonly shared is a merged set holding the parent and its clones. Zen1 identifies
the parent `ssf2` (World 931005) from it. A clone has to be started from a zip named like the clone
(or with `--zip`), because the library lists one set per zip.

# Donkey Kong sound: what is modelled and how accurate it is

Short version: the sound is a **time-domain behavioural simulation of the board's
analogue circuits using the real component values**. It is not a recording, not a
sample player, and not a SPICE simulation. It has **not been compared with a real
board or heard on a speaker**, so nothing here claims hardware-accurate sound.

## How the board makes sound

Donkey Kong has two sound paths (Nintendo TKG-04 sound board):

1. **Music and most effects: an Intel 8035 and an 8-bit DAC.** The Z80 writes a
   command byte to the sound latch (0x7c00) and pulses the 8035's interrupt. The 8035
   runs its own 2 KB program, reads note data from the tune ROM, and
   writes an 8-bit value to port 1, which feeds a resistor-ladder DAC. Port 2 bit 7
   drives a transistor that discharges the DAC node through R20 and C32 (this makes
   notes decay). The DAC output goes through a Sallen-Key low-pass filter.
2. **Three analogue effects with no CPU involved: walk, jump and stomp.** Each is a
   small circuit switched on and off by one bit of latch 6H (bits 0, 1, 2) at 0x7d00 to
   0x7d02. The 8035 does not play them. They are level driven: the circuit runs for as
   long as its bit is held.

The four signals (stomp, jump, walk and DAC) meet in a four-input mixer built around
an amplifier, with 47 kΩ input resistors, a 10 kΩ feedback resistor, a 100 nF filter and
output coupling capacitors.

## What Zen1 implements

| Part | Implementation | Source of the values |
|---|---|---|
| 8035 sound CPU | Own MCS-48 core (`i8035.cpp`), 6 MHz, 15 clocks per machine cycle, timer, T0/T1, ports, BUS and MOVX, interrupt | Intel MCS-48 manual |
| Sound command, latch 6H, P2 feedback (IN2 bit 6) | Own code (`dkong.cpp`) | MAME `dkong_a.cpp` |
| Stomp: 24-bit LS164 noise generator (4 kHz), LS161 counter, Q5 modulated RC, 1N diode mixing, emitter-follower integrator | `DkAnalog` | MAME netlist, same resistor and capacitor values |
| Jump: CD4049 inverter oscillator, NE555 swept by a control-voltage RC, modulated RC envelope, emitter-follower | `DkAnalog` | MAME netlist |
| Walk: CD4049 oscillator, NE555 with control voltage, modulated RC, CR output filter | `DkAnalog` | MAME netlist |
| DAC: 8-bit value times 5 V / 256, discharge transistor with R20·C32 (10 kΩ, 10 µF), Sallen-Key low pass 5.6 kΩ/5.6 kΩ, 22 nF/10 nF | `DkAnalog` | MAME netlist |
| Mixer and amplifier: 4 × 47 kΩ, 10 kΩ feedback, 100 nF, 1 µF coupling, lumped transistor amplifier, 33 µF + 50 kΩ and 4.7 µF + 1 kΩ output filters | `DkAnalog` | MAME netlist |

The circuit structure and every component value were adapted from the discrete sound
netlist of MAME's Donkey Kong driver (`src/mame/nintendo/dkong_a.cpp`, BSD-3-Clause;
see THIRD_PARTY.md). A sample of the values was re-checked against that file. The
code itself is Zen1's own rewrite and runs at 48 kHz, one step per output sample.

## What is exact and what is approximated

Exact, or as exact as the reference netlist:

* component values and the topology of every stage;
* the digital parts: the 8035's instruction behaviour and timing, the 4 kHz LFSR noise
  sequence, the counter, and the latch/command wiring;
* the RC time constants (charge and discharge exponents are computed from the real R and C);
* the decay on the DAC, the DAC scaling and the output filter corners.

Approximated, and the reason it is **not hardware-accurate**:

* **Transistors are not simulated at the device level.** The reference netlist (and so
  Zen1) treats them as switches or as small clamp models: a 0.6 V base-emitter clamp and
  a simplified emitter-follower. A SPICE model would follow the real junction curves.
* **The output amplifier is a lumped approximation**, not a node-by-node simulation.
* **Diodes use a fixed 0.4 V drop** instead of the current-dependent curve.
* **The 555 and CD4049 oscillators are behavioural models** (thresholds and timing from
  the component values), not analogue comparator or gate simulations. Jitter, supply
  noise, temperature and part tolerances are not modelled.
* **The output level is arbitrary.** A fixed 0.7 headroom factor keeps the loudest
  effects below digital full scale; a real cabinet's level depends on its amplifier and
  speaker, which are not part of this board.
* **The board is started already settled.** After a reset, three seconds of silence are
  run through the circuits so the coupling capacitors have charged. A real board makes a
  power-on thump; Zen1 does not.
* **The speech board** of boards that have one is not present (the status bits read 0).
* **The speaker and cabinet are not modelled.**

## What has been measured

Run by `tests/test_dkong.cpp` (the first group needs no ROM) and by one-off harnesses:

| Check | Result |
|---|---|
| Idle board | silent, RMS 0.0002 of full scale |
| Stomp held | decaying burst, about 125 Hz, falls below 10 % of its start level within a second |
| Jump held | tone of 255 to 285 Hz (the 555 formula gives 303 Hz at full control voltage), decays after about 0.5 s |
| Walk held | one short click, about 100 ms |
| DAC step | peak doubles with each doubling of the code from 0x10 to 0x80 (0.074, 0.149, 0.299, 0.586); higher codes compress as the amplifier output approaches its supply (0.623 at 0xC0, 0.632 at 0xFF) |
| DAC note | a 440 Hz square wave written to the DAC comes out at 445 Hz |
| DAC decay | after releasing P2 bit 7 the level falls over the R20·C32 time constant |
| 100 000 frames of random play (real ROM) | no NaN, no clipping, peak below 70 % of full scale |

With the real ROM the sound hardware is driven at the right moments: a start jingle
after Start (command 01), intro music (0F, 02), stage music (08), walk-bit pulses every
12 frames while Mario walks, jump-bit pulses at each jump, and stomp-bit pulses during
the intro and on a death.

## Sound-CPU bugs found by comparing with a recording

A recording of the arcade game (a 5 min 20 s gameplay video supplied by the user, source
board or emulator unknown) showed that the music was wrong. Three wiring and CPU-core
bugs caused it. All three are fixed and covered by tests in `tests/test_dkong.cpp`.

1. **T0 and T1 had the wrong polarity.** On the board they come from the inverted (/Q)
   outputs of latch 6H (MAME: `bit5_q_r`, `bit4_q_r`). Zen1 read the plain outputs, so
   with the latch idle the 8035 saw T1 low, which means "gorilla falling". It played the
   falling sweep over and over, on top of everything else, for the whole game. That
   repeating downward sweep was the main reason the music sounded wrong.
2. **The sound-status bit IN2 bit 6 had the wrong polarity** (MAME: `virtual_p2 bit4_q_r`).
3. **MOVX used the wrong address.** `MOVX A,@R0` reads external memory at the address
   held in R0. The core used the internal-RAM byte that R0 points to instead. Tunes that
   stream from the tune ROM through MOVX read the wrong bytes: for example, the sound
   while Kong carries Pauline off after the 25 m stage came out choppy, at the wrong rhythm.

While checking the core against MAME's MCS-48 implementation, two smaller differences
were also fixed: the timer flag (JTF) and the timer-interrupt request are now separate
latches, and an overflow while the timer interrupt is disabled is no longer kept; JMP and
CALL hold A11 low inside an interrupt routine.

## Comparison with the reference recording

Zen1 was driven through the same scenes with the real ROM set. Each scene was compared
with the recording by correlating log-spectrograms (48 bands, 80 Hz to 6 kHz, 10 ms
steps), and by direct pitch and timing measurement.

| Scene | Spectrogram match (r) | Notes |
|---|---|---|
| Intro: Kong climbs the ladders | 0.98 | same note pitches (within 3 cents); no tempo drift between the intro and the jingle 10 s later (measured to 5 ms) |
| Intro: stomps up the girders | 0.95 | |
| "How high can you get?" (one Kong) | 0.94 | |
| Death jingle | 0.92 to 0.94 | matches three different deaths in the recording |
| 25 m stage-clear jingle | 0.95 | |
| Kong carries Pauline off | 0.95 | was 0.56 before the MOVX fix |
| "How high can you get?" (two Kongs) | 0.94 | |
| Rivets stage music | 0.85 | different gameplay on top |
| 25 m stage, walking with the music | 0.85 | different gameplay on top |
| Jump | warble period 112 ms; the recording's jumps measure about 110 ms | same 210 to 470 Hz range |

## Recording voicing (the default)

The recording is the owner's reference for how the game should sound, and the owner
states it is original 1981 arcade gameplay (the first 6 seconds are the uploader's intro
and were excluded from every measurement). Zen1 therefore applies a **voicing** to its
output by default: two fitted equalisers (one on the music/DAC path, one on the walk, jump
and stomp path) and a soft limiter. Nothing from the recording is played back or sampled:
the notes, timing and waveforms still come from the 8035, the sound ROM and the circuit
models, and the voicing only changes tone and level.

* Fitted on the intro (music: Kong climbing; effects: the stomps up the girders), in 24
  third-octave bands, then checked on later scenes. The fitted gains are the tables in
  `dk_analog.cpp`.
* In the intro after fitting: music and stomps are within about 1 dB of the recording in
  every band from 60 Hz to 4.8 kHz, music within 4 dB at 4.8 to 9.6 kHz and within 1 dB at
  9.6 to 16 kHz, stomps within 1 dB above 4.8 kHz. Level: music -8.0 dBFS (recording -8.0),
  stomps -10.1 (-10.2), stomp-to-music balance -2.1 dB (-2.2).
* The circuit as drawn (MAME's netlist values) remains available: set the environment
  variable `ZEN1_DKONG_CIRCUIT_SOUND=1`. `DkAnalog` itself defaults to the plain circuit.
* To keep the amplifier stage linear the mixer input is padded down and the output restored
  afterwards. Output stays below full scale (soft knee from 0.8).

Differences that remain:

* **Held-out scenes.** "How high can you get?" is about 2 dB quieter than the recording
  after fitting on the intro; other scenes (death jingle, stage clear, rivets) were not
  re-measured band by band after the voicing was added.
* **The recording itself.** It is a compressed capture whose recording chain is unknown, so
  matching it also matches whatever that chain did to the sound. Real boards differ from one
  another (VR2 is a hand-set trimmer).
* **Walk and jump** are shaped by the effects equaliser fitted on the stomps; they were not
  fitted separately because they never play alone in the recording.
* **Power-on.** There is a short click (about 10 ms) when the machine starts, from the 8035's
  first port writes. It is also present with the circuit voicing.

## What has not been verified

* **No comparison with a real board.** Zen1 was compared with one recording whose
  source is unknown (real board or emulator). The structure, pitch and timing match it
  closely; the tone and level are fitted to it by the voicing described above.
* **Nothing was listened to** on a speaker or headphones. Checks used numeric analysis
  (levels, pitch, decay) and a dummy audio device only.
* The reference netlist is itself a model. Where it differs from the board, Zen1 does too.
* Real audio output on the Steam Deck and on the cabinet's amplifier is untested.

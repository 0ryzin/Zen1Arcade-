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
| 100 000 frames of random play (real ROM) | no NaN, no clipping, peak below 90 % of full scale |

With the real ROM the sound hardware is driven at the right moments: a start jingle
after Start (command 01), intro music (0F, 02), stage music (08), walk-bit pulses every
12 frames while Mario walks, jump-bit pulses at each jump, and stomp-bit pulses during
the intro and on a death.

## What has not been verified

* **No comparison with a real Donkey Kong board or a recording of one.** The waveforms
  follow the reference netlist; whether they sound like a cabinet is untested here.
* **Nothing was listened to** on a speaker or headphones. Checks used numeric analysis
  (levels, pitch, decay) and a dummy audio device only.
* The reference netlist is itself a model. Where it differs from the board, Zen1 does too.
* The exact death sound and the silence during the "How high can you get?" screen (about
  four seconds after the start jingle) follow what the game ROM asks the hardware to do;
  that they match a real cabinet is not independently confirmed.
* Real audio output on the Steam Deck and on the cabinet's amplifier is untested.

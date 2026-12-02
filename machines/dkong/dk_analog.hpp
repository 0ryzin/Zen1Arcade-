// SPDX-License-Identifier: GPL-3.0-or-later
//
// The analogue sound section of the Nintendo Donkey Kong board (TKG-04 sound
// PCB), simulated in the time domain from its schematic: the stomp, jump and
// walk circuits with their real component values, the 8-bit DAC with its
// decay transistor and Sallen-Key filter, and the mixer and output amplifier.
//
// The circuit topology, component values and the behavioural models of the
// parts (CD4049 inverter oscillator, NE555 with control voltage, RC networks
// with a clamping transistor, diode mixer, LS164 noise generator) follow
// MAME's dkong discrete sound netlist (src/mame/nintendo/dkong_a.cpp and
// src/devices/sound/disc_*.hxx, BSD-3-Clause, Couriersud, Derrick Renaud and
// others). The code here is Zen1's own rewrite of those models.
//
// This is a behavioural simulation of each stage at 48 kHz, not a SPICE
// simulation of every node: transistors are switches or the simple clamp
// models of the original netlist, and the amplifier stage is a lumped
// approximation. See docs/DONKEY_KONG_SOUND.md for what is and is not exact.
#pragma once

#include <array>
#include <vector>
#include <algorithm>
#include <cstdint>

namespace zen1::dkong {

class DkAnalog {
public:
    static constexpr double kRate = 48000.0;

    DkAnalog();
    void reset();

    // Latch 6H outputs 0, 1 and 2 (walk, jump, stomp): the circuit is level
    // driven, the 8035 does not play these.
    void setWalk(bool on) { walkInv_ = on ? 0 : 1; }
    void setJump(bool on) { jumpInv_ = on ? 0 : 1; }
    void setStomp(bool on) { stompInv_ = on ? 0 : 1; }
    // 8035 port 2 bit 7: the DAC decay transistor (Q7).
    void setDischarge(bool bit7) { dischargeInv_ = bit7 ? 0 : 1; }
    void setDac(std::uint8_t v) { dac_ = v; }

    // Output voicing. false: the circuit as drawn (default of this class). true: the music and the
    // effects are additionally shaped by two fitted equalisers and a soft limiter so that the
    // result matches a reference recording of the original arcade game in tone and level (see
    // docs/DONKEY_KONG_SOUND.md). The notes, timing and waveforms are the same in both modes.
    void setRecordingVoicing(bool on);
    bool recordingVoicing() const { return voiced_; }

    // One output sample (the speaker signal, about -1..1 of full scale).
    double step();

    // Stage outputs in volts, for tests and the documentation.
    double stompOut() const { return outStomp_; }
    double jumpOut() const { return outJump_; }
    double walkOut() const { return outWalk_; }
    double dacOut() const { return outDac_; }

private:
    // ---- building blocks (each is one component group of the schematic) ----
    struct Lfsr {            // three LS164 shift registers, 4 kHz clock
        std::uint32_t reg = 0;
        double tLeft = 0;
        double out = 0;
        void reset();
        double step(double dt);
    };
    struct Counter3 {        // LS161 counting rising edges of the noise, 0..7
        int count = 0;
        int lastClock = 0;
        double step(double clock);
    };
    struct RcDiscMod {       // RC with a modulating transistor (Q5 / Q-walk)
        double rc0 = 0, rc1 = 0, expLow[2]{}, expHigh[4]{}, gain[2]{}, vdGain[4]{};
        double vCap = 0, vp = 5;
        void init(double r1, double r2, double r3, double r4, double c, double vP);
        double step(double in1, double in2);
    };
    struct RcDisc2 {         // capacitor charged through R0 from in0 or discharged through R1
        double exp0 = 0, exp1 = 0, in0 = 0, vOut = 0;
        void init(double r0, double in0v, double r1, double c);
        double step(int sw);
    };
    struct RcIntegrate {     // transistor emitter-follower with RC (Ebers-Moll clamp model)
        double r1 = 0, r2 = 0, r3 = 0, c = 0, vp = 5;
        double gainR1R2 = 0, f = 0, expExp0 = 0, expExp1 = 0, cExp0 = 0, cExp1 = 0, emIc07 = 0;
        double vCap = 0, vCE = 0;
        int type = 1;
        void init(double R1, double R2, double R3, double C, double vP, int t);
        double step(double u);
    };
    struct InverterOsc {     // 4049 with three inverters: RC and RP (type 1 or 2)
        double vB = 5, vOutLow = 0.1, vOutHigh = 4.9, vInFall = 1.5, vInRise = 3.5, clamp = 0.1;
        double w = 0, wc = 0, rp = 0, r1 = 0, tfA = 0, tfB = 0;
        double vCap = 0, vG2Old = 0, out = 0;
        int type = 1;
        std::array<double, 500> tab{};
        void init(double rc, double rP, double c, int t);
        double tf(double x) const;
        double step();
    };
    struct Cv555 {           // NE555 astable with the control voltage pin driven
        double r1 = 47e3, r2 = 27e3, c = 0;
        double tCharge = 0, tDischarge = 0, expCharge = 0, expDischarge = 0;
        double vCap = 0, out = 0, vOutHigh = 4.5, vPos = 5;
        int flipFlop = 1;
        void init(double C);
        double step(double ctrlV);
    };
    struct CvMixer {         // R1/R2/R3/R4/C network that makes the 555 control voltage
        double iIn1[2]{}, rTotal[2]{}, exp[2]{}, r3 = 0, vSup = 5, v = 0;
        void init(double R1, double R2, double R3, double R4, double C);
        double step(int in1, double in2);
    };
    struct CrFilter {        // series C, shunt R (high pass)
        double exponent = 0, vCap = 0;
        void init(double r, double c);
        double step(double in);
    };
    struct Biquad {
        double a1 = 0, a2 = 0, b0 = 0, b1 = 0, b2 = 0, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        void lowPass(double fc, double damp, double rate);
        double step(double in);
    };

    // ---- the three effect circuits ----
    int stompInv_ = 1, jumpInv_ = 1, walkInv_ = 1, dischargeInv_ = 1;
    std::uint8_t dac_ = 0;

    Lfsr noise_;
    Counter3 counter_;
    RcDiscMod stompMod_;
    RcDisc2 stompDisc2_;
    RcIntegrate stompInt_;

    InverterOsc jumpOsc_;
    CvMixer jumpCv_;
    Cv555 jump555_;
    RcDiscMod jumpMod_;
    RcDisc2 jumpDisc2_;
    RcIntegrate jumpInt_;

    InverterOsc walkOsc_;
    CvMixer walkCv_;
    Cv555 walk555_;
    RcDiscMod walkMod_;
    CrFilter walkCr_;

    // ---- DAC path ----
    double dischargeT_ = 0, dischargeOut_ = 0;
    int dischargeState_ = 0;
    Biquad sallen_;

    // ---- recording voicing: linear-phase FIR equalisers (music path and effects path) ----
    struct Fir {
        std::vector<double> h, z;
        std::size_t pos = 0;
        void design(const double* gainDb, std::size_t bands);
        void clear() { std::fill(z.begin(), z.end(), 0.0); pos = 0; }
        double step(double x);
    };
    bool voiced_ = false;
    Fir eqDac_, eqFx_;

    // ---- mixer and amplifier ----
    double mixCapF_ = 0, mixCapAmp_ = 0, mixExpF_ = 0, mixExpAmp_ = 0, mixRTotalInv_ = 0;
    RcIntegrate amp_;
    CrFilter ampHp1_, ampHp2_;

    double outStomp_ = 0, outJump_ = 0, outWalk_ = 0, outDac_ = 0;
};

}  // namespace zen1::dkong

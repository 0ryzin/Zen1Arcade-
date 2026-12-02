// SPDX-License-Identifier: GPL-3.0-or-later
// See dk_analog.hpp for what this models and where the circuit data comes from.
#include "dk_analog.hpp"

#include <algorithm>
#include <cmath>

namespace zen1::dkong {

namespace {
constexpr double kDt = 1.0 / DkAnalog::kRate;
constexpr double kPi = 3.14159265358979323846;
constexpr double kVSup = 5.0;


// Gain (dB) to apply at the band centres below so that the output matches the reference recording.
// Fitted on the intro of the recording (music: Kong climbing, effects: the stomps up the girders)
// and checked on later scenes. The centres are the geometric means of the third-octave edges.
constexpr double kEqCentres[] = {57, 98, 139, 179, 224, 281, 355, 447, 561, 710, 894, 1118, 1414, 1789,
                                 2236, 2806, 3550, 4472, 5612, 7099, 8944, 11180, 14142, 17889};
constexpr double kEqMusicDb[] = {7.4, 4.4, 3.7, 4.1, 4.5, 5.3, 5.7, 6.0, 6.5, 7.0, 7.5, 7.0, 7.0, 8.3, 9.4, 9.6, 9.7, 11.0, 17.2, 26.8, 30.8, 48.7, 41.1, 22.9};
constexpr double kEqFxDb[] = {10.3, 9.5, 8.8, 8.8, 9.5, 9.6, 9.1, 9.4, 9.8, 10.4, 10.8, 10.4, 10.7, 11.9, 12.7, 12.7, 13.0, 13.7, 17.2, 21.7, 21.5, 26.6, 20.6, 8.7};
constexpr std::size_t kEqBands = sizeof(kEqCentres) / sizeof(kEqCentres[0]);
constexpr std::size_t kEqTaps = 255;
// The equalisers raise the level by up to 20 dB, which would drive the amplifier stage into its supply
// limits (that is not part of the intended voicing). The mixer input is padded down by this factor
// and the output restored afterwards, so the amplifier stays in its linear range.
constexpr double kVoicePad = 0.25;

double par(double a, double b) { return a * b / (a + b); }
double divider(double r1, double r2) { return r2 / (r1 + r2); }   // fraction across r2
double chargeExp(double rc) { return 1.0 - std::exp(-kDt / rc); }
double dischargeExp(double rc) { return std::exp(-kDt / rc); }

// Component values of the TKG-04 sound board (ohms and farads).
constexpr double R3 = 5.1e3, R4 = 2e3, R5 = 750, R6 = 4.7e3, R7 = 10e3, R8 = 100e3, R9 = 10e3, R10 = 10e3;
constexpr double R15 = 5.6e3, R16 = 5.6e3, R17 = 10e3, R18 = 4.7e3, R20 = 10e3;
constexpr double R25 = 5.1e3, R26 = 2e3, R27 = 150, R28 = 4.7e3, R29 = 10e3, R30 = 100e3, R31 = 10e3, R32 = 10e3;
constexpr double R35 = 1e3, R36 = 1e3, R38 = 18e3, R39 = 3.3e6, R44 = 1.2e3, R45 = 10e3, R46 = 12e3, R47 = 4.3e3;
constexpr double R48 = 43e3, R49 = 1.2e3, R50 = 10e3, R51 = 10e3;
constexpr double R1m = 47e3, R2m = 47e3, R14m = 47e3, R24m = 47e3;   // the four mixer input resistors
constexpr double C12 = 1e-6, C13 = 33e-6, C16 = 1e-6, C17 = 4.7e-6, C18 = 1e-6, C19 = 1e-6, C20 = 3.3e-6, C21 = 1e-6;
constexpr double C23 = 4.7e-6, C24 = 10e-6, C25 = 3.3e-6, C26 = 3.3e-6, C29 = 3.3e-6, C30 = 10e-6, C32 = 10e-6;
constexpr double C159 = 100e-9;
constexpr double kDiode = 0.4;   // 1N5553 at 1 mA
}  // namespace

// ----------------------------------------------------------------- noise

void DkAnalog::Lfsr::reset() {
    reg = 0;
    tLeft = 0;
    // Initial feedback: XOR of bits 10 and 23, stored as bit 24.
    const std::uint32_t fb = ((reg >> 10) ^ (reg >> 23)) & 1;
    reg = (reg & 0x1ffffff) | (fb << 24);
    out = 0;
}

double DkAnalog::Lfsr::step(double dt) {
    const double tClock = 1.0 / 4000.0;   // 2VF: 4 kHz noise clock
    const double cycles = (tLeft + dt) / tClock;
    const int inc = static_cast<int>(cycles);
    tLeft = (cycles - inc) * tClock;
    int fbresult = 0;
    for (int i = 0; i < inc; ++i) {
        fbresult = static_cast<int>((reg >> 24) & 1);
        fbresult ^= 1;                                   // F1: inverted
        reg = ((reg << 1) | static_cast<std::uint32_t>(fbresult)) & 0xffffff;
        const std::uint32_t fb = ((reg >> 10) ^ (reg >> 23)) & 1;   // F0: XOR of bits 10 and 23
        reg |= fb << 24;
        fbresult = static_cast<int>(fb);
    }
    if (inc > 0) out = fbresult ? 1.0 : 0.0;    // output is the result of F0
    return out;
}

double DkAnalog::Counter3::step(double clock) {
    const int c = static_cast<int>(clock) != 0;
    if (c != lastClock) {
        lastClock = c;
        if (c == 1) count = (count + 1) & 7;   // rising edge, 0..7
    }
    return count;
}

// ------------------------------------------------------- RC building blocks

void DkAnalog::RcDiscMod::init(double r1, double r2, double r3, double r4, double c, double vP) {
    vp = vP;
    double rc[2], rc2[2];
    rc[0] = std::max(r1 + r2, 1.0);
    expLow[0] = dischargeExp(c * rc[0]);
    gain[0] = divider(rc[0], r4);
    rc[1] = std::max(r2, 1.0);
    expLow[1] = dischargeExp(c * rc[1]);
    gain[1] = divider(rc[1], r4);
    rc2[0] = r4;
    rc2[1] = par(r3, r4);
    expHigh[0] = dischargeExp(c * (rc[0] + rc2[0])); vdGain[0] = divider(rc[0], rc2[0]);
    expHigh[1] = dischargeExp(c * (rc[1] + rc2[0])); vdGain[1] = divider(rc[1], rc2[0]);
    expHigh[2] = dischargeExp(c * (rc[0] + rc2[1])); vdGain[2] = divider(rc[0], rc2[1]);
    expHigh[3] = dischargeExp(c * (rc[1] + rc2[1])); vdGain[3] = divider(rc[1], rc2[1]);
    vCap = 0;
}

double DkAnalog::RcDiscMod::step(double in1, double in2) {
    const int mod1 = in1 > 0.5, mod2 = in2 > 0.6;
    const int mod = (mod2 << 1) + mod1;
    const double u = mod1 ? 0 : vp;
    double diff = u - vCap;
    const double vD = diff * vdGain[mod];
    double out;
    if (vD < -0.6) {   // the transistor's base-emitter junction clamps the network
        diff = u + 0.6 - vCap;
        diff -= diff * expLow[mod1];
        vCap += diff;
        out = mod2 ? 0 : -0.6;
    } else {
        diff -= diff * expHigh[mod];
        vCap += diff;
        out = mod2 ? 0 : (u - vCap) * gain[mod1];
    }
    return out;
}

void DkAnalog::RcDisc2::init(double r0, double in0v, double r1, double c) {
    exp0 = dischargeExp(r0 * c);
    exp1 = dischargeExp(r1 * c);
    in0 = in0v;
    vOut = 0;
}

double DkAnalog::RcDisc2::step(int sw) {
    double diff = (sw == 0 ? in0 : 0.0) - vOut;
    diff -= diff * (sw == 0 ? exp0 : exp1);
    vOut += diff;
    return vOut;
}

namespace {
constexpr double kIes = 7e-15, kAlphaT = 0.99, kKT = 0.026;
double emIc(double x) { return kAlphaT * kIes * std::exp(x / kKT - 1.0); }
}  // namespace

void DkAnalog::RcIntegrate::init(double R1, double R2, double R3p, double C, double vP, int t) {
    r1 = R1; r2 = R2; r3 = R3p; c = C; vp = vP; type = t;
    vCap = 0; vCE = 0;
    gainR1R2 = divider(r1, r2);
    const double r = r1 / r2 * r3 + r1 + r3;
    f = divider(r3, r2);
    const double exponent0 = -1.0 * r * f * c;
    const double exponent1 = -1.0 * (r1 + r2) * c;
    expExp0 = std::exp(kDt / exponent0);
    expExp1 = std::exp(kDt / exponent1);
    cExp0 = c / exponent0 * expExp0;
    cExp1 = c / exponent1 * expExp1;
    emIc07 = emIc(0.7);
}

double DkAnalog::RcIntegrate::step(double u) {
    double diff, iQ, iC, RG, vE, iQc;
    if (u - 0.7 < vCap * gainR1R2) {   // discharging
        diff = 0.0 - vCap;
        iC = cExp1 * diff;
        diff -= diff * expExp1;
        vCap += diff;
        iQ = 0;
        vE = vCap * gainR1R2;
        RG = vE / iC;
    } else {                            // charging
        diff = (vp - vCE) * f - vCap;
        iC = 0.0 - cExp0 * diff;
        diff -= diff * expExp0;
        vCap += diff;
        iQ = iC + (iC * r1 + vCap) / r2;
        RG = (vp - vCE) / iQ;
        vE = (RG - r3) / RG * (vp - vCE);
    }
    if (u > 0.7 + vE) {
        vE = u - 0.7;
        iQc = emIc07;
    } else {
        iQc = emIc(u - vE);
    }
    vCE = std::min(vp - 0.1, vp - RG * iQc);
    vCE = std::max(vCE, 0.1);
    vCE = 0.1 * vCE + 0.9 * (vp - vE - iQ * r3);
    switch (type) {
    case 1: return vCap;
    case 2: return vE;
    default: return std::max(0.0, vp - iQ * r3);
    }
}

// ----------------------------------------------------------- 4049 oscillator

void DkAnalog::InverterOsc::init(double rc, double rP, double c, int t) {
    type = t;
    r1 = rc; rp = rP;
    w = std::exp(-kDt / (rc * c));
    wc = std::exp(-kDt / ((rc * rP) / (rP + rc) * c));
    vCap = vG2Old = out = 0;
    tfB = (std::log(0.0 - std::log(vOutLow / vB)) - std::log(0.0 - std::log(vOutHigh / vB))) / std::log(vInRise / vInFall);
    tfA = std::log(0.0 - std::log(vOutLow / vB)) - tfB * std::log(vInRise / vB);
    tfA = std::exp(tfA);
    for (std::size_t i = 0; i < tab.size(); ++i) {
        const double x = static_cast<double>(i) / static_cast<double>(tab.size() - 1) * vB / vB;
        tab[i] = x > 0 ? vB * std::exp(-tfA * std::pow(x, tfB)) : vB;
    }
}

double DkAnalog::InverterOsc::tf(double x) const {
    if (x < 0.0) return vB;
    if (x <= vB) return tab[static_cast<std::size_t>(static_cast<double>(tab.size() - 1) * x / vB)];
    return tab.back();
}

double DkAnalog::InverterOsc::step() {
    double vG2, vG3, vI = vCap + vG2Old;
    if (type == 1) {
        const double vG1 = tf(vI);
        vG2 = tf(vG1);
        vG3 = tf(vG2);
    } else {
        vG3 = tf(vI);
        vG2 = tf(vG3);
    }
    bool clamped = false;
    if (vI < -clamp) { vI = -clamp; clamped = true; }
    else if (vI > vB + clamp) { vI = vB + clamp; clamped = true; }
    double diff;
    if (clamped) {
        const double ratio = rp / (rp + r1);
        diff = vG3 * ratio - (vCap + vG2) + vI * (1.0 - ratio);
        diff -= diff * wc;
    } else {
        diff = vG3 - (vCap + vG2);
        diff -= diff * w;
    }
    vCap += diff;
    vG2Old = vG2;
    out = vG3;
    return out;
}

// --------------------------------------------------------------- 555 and CV

void DkAnalog::Cv555::init(double C) {
    c = C;
    tCharge = (r1 + r2) * c;
    tDischarge = r2 * c;
    expCharge = chargeExp(tCharge);
    expDischarge = chargeExp(tDischarge);
    flipFlop = 1;
    vCap = 0;
    out = 0;
}

double DkAnalog::Cv555::step(double cv) {
    if (cv < 0.25) return out;   // the real circuit would run far out of range; hold
    const double threshold = cv, trigger = cv / 2.0;
    int ff = flipFlop;
    double v = vCap;
    if (v >= threshold) ff = 0;
    else if (v <= trigger) ff = 1;
    const double vCharge = vPos;
    double dt = kDt, xTime = 0;
    bool updateExp = false;
    double exponent = 0;
    int guard = 0;
    do {
        double vNext;
        if (ff) {
            exponent = updateExp ? 1.0 - std::exp(-dt / tCharge) : expCharge;
            vNext = v + (vCharge - v) * exponent;
            dt = 0;
            if (vNext >= threshold) {
                dt = tCharge * std::log(1.0 / (1.0 - ((vNext - threshold) / (vCharge - v))));
                xTime = dt;
                vNext = threshold;
                ff = 0;
                updateExp = true;
            }
        } else {
            exponent = updateExp ? 1.0 - std::exp(-dt / tDischarge) : expDischarge;
            vNext = v - v * exponent;
            dt = 0;
            if (vNext <= trigger) {
                if (vNext < trigger) dt = tDischarge * std::log(1.0 / (1.0 - ((trigger - vNext) / v)));
                xTime = dt;
                vNext = trigger;
                ff = 1;
                updateExp = true;
            }
        }
        v = vNext;
    } while (dt > 0 && ++guard < 16);
    vCap = v;
    xTime /= kDt;
    if (xTime == 0) xTime = 1.0;
    out = vOutHigh * (ff ? xTime : (1.0 - xTime));   // "energy" output: the duty within this sample
    flipFlop = ff;
    return out;
}

void DkAnalog::CvMixer::init(double R1, double R2, double R3p, double R4, double C) {
    r3 = R3p;
    iIn1[0] = kVSup / (R1 + R2);
    iIn1[1] = 0;
    const double rIn0 = par(R1 + R2, r3), rIn1 = par(R2, r3);
    const double cvR = par(5e3, 10e3);   // the 555's internal divider at its control pin
    rTotal[0] = par(rIn0 + R4, cvR);
    rTotal[1] = par(rIn1 + R4, cvR);
    exp[0] = chargeExp(rTotal[0] * C);
    exp[1] = chargeExp(rTotal[1] * C);
    v = 0;
}

double DkAnalog::CvMixer::step(int in1, double in2) {
    double i = kVSup / 5e3;
    i += iIn1[in1 ? 1 : 0];
    i += in2 / r3;
    v += (i * rTotal[in1 ? 1 : 0] - v) * exp[in1 ? 1 : 0];
    return v;
}

void DkAnalog::CrFilter::init(double r, double c) {
    exponent = chargeExp(r * c);
    vCap = 0;
}

double DkAnalog::CrFilter::step(double in) {
    const double vOut = in - vCap;
    vCap += vOut * exponent;
    return vOut;
}

void DkAnalog::Biquad::lowPass(double fc, double d, double rate) {
    const double twoOverT = 2 * rate, twoOverT2 = twoOverT * twoOverT;
    const double wc = rate * 2.0 * std::tan(kPi * fc / rate);   // pre-warped
    const double wc2 = wc * wc;
    const double den = twoOverT2 + d * wc * twoOverT + wc2;
    a1 = 2.0 * (-twoOverT2 + wc2) / den;
    a2 = (twoOverT2 - d * wc * twoOverT + wc2) / den;
    b0 = b2 = wc2 / den;
    b1 = 2.0 * b0;
}

double DkAnalog::Biquad::step(double in) {
    const double out = -a1 * y1 - a2 * y2 + b0 * in + b1 * x1 + b2 * x2;
    x2 = x1; x1 = in; y2 = y1; y1 = out;
    return out;
}

// ----------------------------------------------------------------- the board


void DkAnalog::Fir::design(const double* gainDb, std::size_t bands) {
    // Frequency sampling: interpolate the gain over log frequency, inverse DFT, Hann window.
    const std::size_t n = kEqTaps, mid = n / 2;
    auto gainAt = [&](double f) {
        if (f <= kEqCentres[0]) return std::pow(10.0, gainDb[0] / 20.0);
        if (f >= kEqCentres[bands - 1]) return std::pow(10.0, gainDb[bands - 1] / 20.0);
        std::size_t i = 1;
        while (kEqCentres[i] < f) ++i;
        const double t = std::log(f / kEqCentres[i - 1]) / std::log(kEqCentres[i] / kEqCentres[i - 1]);
        return std::pow(10.0, (gainDb[i - 1] + t * (gainDb[i] - gainDb[i - 1])) / 20.0);
    };
    const std::size_t grid = 1024;   // frequency samples between 0 and Nyquist
    h.assign(n, 0.0);
    for (std::size_t k = 0; k < n; ++k) {
        const double m = static_cast<double>(k) - static_cast<double>(mid);
        double s = 0;
        for (std::size_t g = 0; g < grid; ++g) {
            const double f = (static_cast<double>(g) + 0.5) * (kRate / 2) / static_cast<double>(grid);
            s += gainAt(f) * std::cos(2 * kPi * f * m / kRate);
        }
        const double w = 0.5 + 0.5 * std::cos(kPi * m / static_cast<double>(mid));
        h[k] = s / static_cast<double>(grid) * w;
    }
    z.assign(n, 0.0);
    pos = 0;
}

double DkAnalog::Fir::step(double x) {
    const std::size_t n = h.size();
    z[pos] = x;
    double acc = 0;
    std::size_t j = pos;
    for (std::size_t k = 0; k < n; ++k) {
        acc += h[k] * z[j];
        j = j == 0 ? n - 1 : j - 1;
    }
    pos = pos + 1 == n ? 0 : pos + 1;
    return acc;
}

DkAnalog::DkAnalog() { reset(); }

void DkAnalog::setRecordingVoicing(bool on) {
    if (voiced_ == on) return;
    voiced_ = on;
    // The equalisers start empty, which moves the idle level of the coupling capacitors: let the
    // circuit settle again (silently) so switching modes does not produce a thump.
    eqDac_.clear();
    eqFx_.clear();
    for (int i = 0; i < static_cast<int>(2.0 * kRate); ++i) step();
}

void DkAnalog::reset() {
    stompInv_ = jumpInv_ = walkInv_ = dischargeInv_ = 1;
    dac_ = 0;
    noise_.reset();
    counter_ = Counter3{};

    // Stomp: Q5 with C21, C20 via R8/R7, the noise through D3, the emitter follower Q4.
    stompMod_.init(R10, 0, 0, R9, C21, kVSup);
    stompDisc2_.init(R8 + R7, kVSup, R7, C20);
    stompInt_.init(R5, par(R4 + R3, R6), 0, C19, kVSup, 1);

    // Jump: oscillator, 555 swept by its control voltage, envelope.
    jumpOsc_.init(R38, R39, C26, 1);
    jumpCv_.init(R32, R50, R51, R49, C24);
    jump555_.init(47e-9);
    jumpMod_.init(R32, 0, 0, R31, C18, kVSup);
    jumpDisc2_.init(R30 + R29, kVSup, R29, C17);
    jumpInt_.init(R27, par(R28, R26 + R25), 0, C16, kVSup, 1);

    // Walk: oscillator (type 2), 555, the modulated RC and its output filter.
    walkOsc_.init(R47, R48, C30, 2);
    walkCv_.init(R36, R45, R46, R44, C29);
    walk555_.init(33e-9);
    walkMod_.init(R36, R18, R35, R17, C25, kVSup);
    walkCr_.init(R15 + R16, C23);

    // DAC decay (Q7, R20, C32) and the 5.6k/5.6k, 22n/10n Sallen-Key low pass.
    dischargeT_ = 0; dischargeOut_ = 0; dischargeState_ = 0;
    {
        const double c1 = 22e-9, c2 = 10e-9, r1 = 5.6e3, r2 = 5.6e3;
        const double freq = 1.0 / (2.0 * kPi * std::sqrt(c1 * c2 * r1 * r2));
        const double q = std::sqrt(c1 * c2 * r1 * r2) / (c2 * (r1 + r2));
        sallen_ = Biquad{};
        sallen_.lowPass(freq, 1.0 / q, kRate);
    }

    // Mixer: four 47k inputs into the amplifier with a 10k feedback, 100 nF
    // low pass and a 1 uF output coupling capacitor.
    mixCapF_ = mixCapAmp_ = 0;
    const double rTotal = 1.0 / R1m + 1.0 / R2m + 1.0 / R14m + 1.0 / R24m + 1.0 / 10e3;
    mixRTotalInv_ = 1.0 / rTotal;
    mixExpF_ = chargeExp(mixRTotalInv_ * C159);
    mixExpAmp_ = chargeExp(100e3 * C12);
    amp_.init(0, 150, 1000, 33e-6, kVSup, 3);
    ampHp1_.init(50e3, C13);
    ampHp2_.init(1e3, 4.7e-6);
    outStomp_ = outJump_ = outWalk_ = outDac_ = 0;
    eqDac_.design(kEqMusicDb, kEqBands);
    eqFx_.design(kEqFxDb, kEqBands);

    // The stage outputs idle at a DC level and the coupling capacitors need about a second to
    // charge, which is the board's power-on thump. Run three seconds of silence so a freshly
    // started machine behaves like a board that has been powered for a while.
    for (int i = 0; i < static_cast<int>(3.0 * kRate); ++i) step();
}

double DkAnalog::step() {
    // -- stomp --
    const double n = noise_.step(kDt);
    const double cnt = counter_.step(n);
    const double n13 = cnt > 3 ? kVSup : 0.0;
    const double n15 = stompMod_.step(stompInv_, 0.0);
    const int n16 = n15 > 0.6 ? 1 : 0;
    const double n17 = stompDisc2_.step(n16);
    const double n20 = std::max(0.0, std::max(n17 - kDiode, n13 - kDiode * 2));
    const double n22 = stompInt_.step(n20);
    outStomp_ = n22 * (R3 / (R3 + R4));

    // -- jump --
    const double n25 = jumpOsc_.step();
    const double n28 = jumpCv_.step(jumpInv_, n25);
    const double n29 = jump555_.step(n28);
    const double n33 = jumpMod_.step(jumpInv_, 0.0);
    const int n34 = n33 > 0.6 ? 1 : 0;
    const double n35 = jumpDisc2_.step(n34);
    const double n38 = std::max(0.0, std::max(n35 - kDiode, n29 - kDiode * 2));
    const double n39 = jumpInt_.step(n38);
    outJump_ = n39 * (R25 / (R26 + R25));

    // -- walk --
    const double n51 = walkOsc_.step();
    const double n54 = walkCv_.step(walkInv_, n51);
    const double n55 = walk555_.step(n54);
    const double n60 = walkMod_.step(walkInv_, n55);
    outWalk_ = walkCr_.step(n60) * (R15 / (R15 + R16));

    // -- DAC: decay transistor, then the Sallen-Key filter --
    double n70;
    if (dischargeState_ == 0) {          // waiting for the discharge input to go high (inverted: 1)
        if (dischargeInv_) { dischargeState_ = 1; dischargeT_ = 0; }
        n70 = 0;
    } else if (dischargeInv_) {
        n70 = std::exp(dischargeT_ / (-1.0 * R20 * C32));
        dischargeT_ += kDt;
    } else {
        dischargeState_ = 0;
        n70 = 0;
    }
    const double dacV = dac_ * kVSup / 256.0;
    const double n71 = dacV * ((dischargeInv_ ? 0.0 : 1.0) + n70);
    outDac_ = sallen_.step(n71) * 0.90;   // VR2 (DAC volume) at its factory setting of 90 %

    // -- mixer and amplifier --
    double iFx = outStomp_ / R2m + outJump_ / R24m + outWalk_ / R14m;
    double iDac = outDac_ / R1m;
    if (voiced_) {
        iFx = eqFx_.step(iFx);
        iDac = eqDac_.step(iDac);
    }
    const double vIn = voiced_ ? (iFx + iDac) * kVoicePad : iFx + iDac;
    const double v = vIn * mixRTotalInv_;
    mixCapF_ += (v - mixCapF_) * mixExpF_;
    double vm = mixCapF_;
    mixCapAmp_ += (vm - mixCapAmp_) * mixExpAmp_;
    vm -= mixCapAmp_;

    const double n289 = vm + kVSup * 43.0 / (100.0 + 43.0);
    const double n294 = amp_.step(n289);
    const double n295 = ampHp1_.step(n294);
    const double n296 = ampHp2_.step(n295);
    // The circuit's 3.41 V swing is mapped to the output range as MAME does and routed at 0.9. The
    // absolute level of a real cabinet depends on its monitor/speaker amp, so a fixed 0.7 headroom
    // factor keeps the loudest effects (the death jingle) from hitting digital full scale.
    const double out = n296 * (3.41 / kVSup) * 0.90 * 0.70 * (voiced_ ? 1.0 / kVoicePad : 1.0);
    if (!voiced_) return out;
    // Soft limiter: the recording is about 8 dB louder than the plain circuit, so the loudest
    // effects would clip. Linear up to 0.8 of full scale, then a smooth knee.
    const double a = std::fabs(out);
    if (a <= 0.8) return out;
    const double lim = 0.8 + 0.2 * std::tanh((a - 0.8) / 0.2);
    return out < 0 ? -lim : lim;
}

}  // namespace zen1::dkong

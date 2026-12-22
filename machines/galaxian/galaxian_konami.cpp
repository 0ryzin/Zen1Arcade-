// SPDX-License-Identifier: GPL-3.0-or-later
//
// Konami's boards on Galaxian video hardware (1981): Frogger, Scramble, Super Cobra. Memory
// maps, port chips, sound section, Scramble's protection and star twinkle follow MAME's
// galaxian driver (src/mame/galaxian, BSD-3-Clause, copyright-holders: Aaron Giles,
// Couriersud, Stephane Humbert, Robbbert).
//
// Not reproduced: the RC filters the sound program switches in and out behind each AY channel
// (the notes are right, the tone is brighter than on the board).
#include "galaxian.hpp"

#include <ymfm_ssg.h>

extern "C" {
#include "z80.h"
}

#include <algorithm>
#include <cmath>

namespace zen1::galaxian {

namespace {
constexpr double kSoundClock = 14'318'181.0 / 8.0;  // sound Z80 and AY chips
}

struct KonamiIo::Ay : ymfm::ymfm_interface {
    ymfm::ssg_engine engine{*this};
    KonamiIo* io = nullptr;  // the first chip's ports are the sound latch and the timer
    std::uint8_t address = 0;
    std::uint8_t ymfm_external_read(ymfm::access_class type, std::uint32_t port) override {
        if (type != ymfm::ACCESS_IO || !io) return 0xff;
        return port == 0 ? io->latch_ : io->timer();
    }
    double step() {
        engine.clock();
        ymfm::ssg_engine::output_data out;
        engine.output(out);
        return (out.data[0] + out.data[1] + out.data[2]) / 32768.0;
    }
};

KonamiIo::KonamiIo(Board board, std::vector<std::uint8_t> rom) : board_(board), rom_(std::move(rom)) {
    rom_.resize(0x2000, 0xff);
    cpu_ = std::make_unique<::z80>();
    ay_[0] = std::make_unique<Ay>();
    ay_[0]->io = this;
    if (board != Board::Frogger) ay_[1] = std::make_unique<Ay>();
    reset();
}

KonamiIo::~KonamiIo() = default;

void KonamiIo::reset() {
    z80_init(cpu_.get());
    cpu_->userdata = this;
    cpu_->read_byte = [](void* u, std::uint16_t a) { return static_cast<KonamiIo*>(u)->soundRead(a); };
    cpu_->write_byte = [](void* u, std::uint16_t a, std::uint8_t v) { static_cast<KonamiIo*>(u)->soundWrite(a, v); };
    cpu_->port_in = [](::z80* z, std::uint8_t p) { return static_cast<KonamiIo*>(z->userdata)->portIn(p); };
    cpu_->port_out = [](::z80* z, std::uint8_t p, std::uint8_t v) { static_cast<KonamiIo*>(z->userdata)->portOut(p, v); };
    ram_.fill(0);
    for (auto& p : ppi_) p = Ppi{};
    latch_ = 0;
    protState_ = 0;
    protResult_ = 0;
    target_ = ayClock_ = sum_ = last_ = 0;
    count_ = 0;
    for (auto& a : ay_)
        if (a) { a->engine.reset(); a->address = 0; }
}

// ---- 8255s: chip 0 reads the panel, chip 1 talks to the sound board (and the protection) ----

std::uint8_t KonamiIo::ppiRead(int chip, int reg) {
    const auto& p = ppi_[chip];
    if (reg == 3) return p.control;
    // Control bits that make a port an input: A 0x10, B 0x02, C 0x08 (high half) and 0x01 (low half).
    std::uint8_t mask = 0;
    if (reg == 0) mask = (p.control & 0x10) ? 0xff : 0;
    if (reg == 1) mask = (p.control & 0x02) ? 0xff : 0;
    if (reg == 2) mask = static_cast<std::uint8_t>(((p.control & 0x08) ? 0xf0 : 0) | ((p.control & 0x01) ? 0x0f : 0));
    std::uint8_t in = 0xff;
    if (chip == 0) {
        in = in_[static_cast<size_t>(reg)];
        if (reg == 2 && board_ == Board::Scramble) {  // two bits of the panel port come from the protection chip
            in = static_cast<std::uint8_t>(in & ~0xa0);
            if (!(protResult_ & 0x80)) in |= 0xa0;  // active low
        }
    } else if (reg == 2) {
        in = board_ == Board::Scramble ? protResult_ : 0x00;
    }
    return static_cast<std::uint8_t>((in & mask) | (p.out[static_cast<size_t>(reg)] & ~mask));
}

void KonamiIo::ppiWrite(int chip, int reg, std::uint8_t v) {
    auto& p = ppi_[chip];
    auto set = [&](int port, std::uint8_t value) {
        const std::uint8_t old = p.out[static_cast<size_t>(port)];
        p.out[static_cast<size_t>(port)] = value;
        if (chip != 1) return;
        if (port == 0) latch_ = value;
        // Bit 3 falling interrupts the sound CPU; the line is held until it answers. Bit 4 mutes.
        if (port == 1 && (old & 0x08) && !(value & 0x08)) z80_gen_int(cpu_.get(), 0xff);
        if (port == 2 && board_ == Board::Scramble) protection(value);
    };
    if (reg < 3) {
        set(reg, v);
    } else if (v & 0x80) {
        p.control = v;
        p.out.fill(0);
    } else {  // set or clear one bit of port C
        const int bit = 1 << ((v >> 1) & 7);
        set(2, static_cast<std::uint8_t>((v & 1) ? p.out[2] | bit : p.out[2] & ~bit));
    }
}

// The chip at 6J works on nibbles; MAME's description of what it answers.
void KonamiIo::protection(std::uint8_t v) {
    protState_ = (protState_ << 4) | (v & 0x0f);
    const int n1 = (protState_ >> 8) & 0x0f, n2 = (protState_ >> 4) & 0x0f;
    switch (protState_ & 0x0f) {
        case 0x6: protResult_ ^= 0x80; break;
        case 0x9: protResult_ = static_cast<std::uint8_t>(std::min(n1 + 1, 0xf) << 4); break;
        case 0xb: protResult_ = static_cast<std::uint8_t>(std::max(n2 - n1, 0) << 4); break;
        case 0xa: protResult_ = 0; break;
        case 0xf: protResult_ = static_cast<std::uint8_t>(std::max(n1 - n2, 0) << 4); break;
        default: break;
    }
}

// ---- sound board ----

std::uint8_t KonamiIo::timer() const {
    // A chain of counters from 14.318 MHz: 256 x 2 x 8 x 5 x 2 clocks.
    std::uint32_t c = static_cast<std::uint32_t>((static_cast<std::uint64_t>(cpu_->cyc) * 8) % 40960);
    int hi = 0;
    if (c >= 20480) { hi = 1; c -= 20480; }
    const int b6 = (c >> 14) & 1, b5 = (c >> 13) & 1, b4 = (c >> 11) & 1;
    if (board_ == Board::Frogger)  // bits 3 and 5 crossed
        return static_cast<std::uint8_t>((hi << 7) | (b6 << 6) | (1 << 5) | (b4 << 4) | (b5 << 3) | 0x06);
    return static_cast<std::uint8_t>((hi << 7) | (b6 << 6) | (b5 << 5) | (b4 << 4) | 0x0e);
}

std::uint8_t KonamiIo::soundRead(std::uint16_t a) {
    if (board_ == Board::Frogger) {
        a &= 0x7fff;
        if (a < 0x2000) return rom_[a];
        if (a >= 0x4000 && a < 0x6000) return ram_[a & 0x3ff];
        return 0xff;
    }
    if (a < 0x2000) return rom_[a];
    if (a >= 0x8000 && (a & 0x1000) == 0) return ram_[a & 0x3ff];
    return 0xff;
}

void KonamiIo::soundWrite(std::uint16_t a, std::uint8_t v) {
    if (board_ == Board::Frogger) {
        a &= 0x7fff;
        if (a >= 0x4000 && a < 0x6000) ram_[a & 0x3ff] = v;
        return;  // 0x6000-0x7fff: filter switches
    }
    if (a >= 0x8000 && (a & 0x1000) == 0) ram_[a & 0x3ff] = v;
}

std::uint8_t KonamiIo::portIn(std::uint8_t p) {
    std::uint8_t r = 0xff;
    if (board_ == Board::Frogger) {
        if (p & 0x40) r &= ay_[0]->engine.read(ay_[0]->address);
        return r;
    }
    if (p & 0x20) r &= ay_[1]->engine.read(ay_[1]->address);
    if (p & 0x80) r &= ay_[0]->engine.read(ay_[0]->address);
    return r;
}

void KonamiIo::portOut(std::uint8_t p, std::uint8_t v) {
    auto address = [&](int n) { ay_[n]->address = v & 0x0f; };
    auto data = [&](int n) { ay_[n]->engine.write(ay_[n]->address, v); };
    if (board_ == Board::Frogger) {
        if (p & 0x40) data(0);
        else if (p & 0x80) address(0);
        return;
    }
    if (p & 0x10) address(1);
    else if (p & 0x20) data(1);
    if (p & 0x40) address(0);
    else if (p & 0x80) data(0);
}

void KonamiIo::run(double seconds) {
    target_ += seconds * kSoundClock;
    ::z80* z = cpu_.get();
    while (static_cast<double>(z->cyc) < target_) z80_step(z);
    // The timer counts from the CPU clock, so it is wound back by whole timer periods only.
    if (z->cyc > 1'000'000'000UL) {
        const unsigned long back = 900'000'000UL / 40960UL * 40960UL;
        z->cyc -= back;
        target_ -= static_cast<double>(back);
    }
    ayClock_ += seconds * kSoundClock / 8.0;
    while (ayClock_ >= 1.0) {
        ayClock_ -= 1.0;
        for (auto& a : ay_)
            if (a) sum_ += a->step();
        ++count_;
    }
}

double KonamiIo::sample() {
    if (count_ > 0) {
        last_ = sum_ / count_ / (ay_[1] ? 6.0 : 3.0);
        sum_ = 0;
        count_ = 0;
    }
    return (ppi_[1].out[1] & 0x10) ? 0.0 : last_;
}

// ---- main CPU maps ----

std::uint8_t GalaxianMachine::readKonami(std::uint16_t a) {
    if (a < rom_.size()) return rom_[a];
    if (board_ == Board::Frogger) {
        if (a >= 0x8000 && a < 0x8800) return ram_[a & 0x7ff];
        if (a >= 0xa800 && a < 0xb000) return vram_[a & 0x3ff];
        if (a >= 0xb000 && a < 0xb800) return obj_[a & 0xff];
        if (a >= 0xc000) {
            std::uint8_t r = 0xff;
            if (a & 0x1000) r &= konami_->ppiRead(1, (a >> 1) & 3);
            if (a & 0x2000) r &= konami_->ppiRead(0, (a >> 1) & 3);
            return r;
        }
        return 0xff;
    }
    if (board_ == Board::Scramble) {
        if (a < 0x4800) return ram_[a & 0x7ff];
        if (a < 0x5000) return vram_[a & 0x3ff];
        if (a < 0x5800) return obj_[a & 0xff];
        if (a >= 0x8000) {
            std::uint8_t r = 0xff;
            if (a & 0x0100) r &= konami_->ppiRead(0, a & 3);
            if (a & 0x0200) r &= konami_->ppiRead(1, a & 3);
            return r;
        }
        return 0xff;
    }
    switch ((a & 0xbfff) >> 11) {  // Super Cobra; A14 is not decoded
        case 0x8000 >> 11: return ram_[a & 0x7ff];
        case 0x8800 >> 11: return vram_[a & 0x3ff];
        case 0x9000 >> 11: return obj_[a & 0xff];
        case 0x9800 >> 11: return konami_->ppiRead(0, a & 3);
        case 0xa000 >> 11: return konami_->ppiRead(1, a & 3);
        default: return 0xff;
    }
}

void GalaxianMachine::writeKonami(std::uint16_t a, std::uint8_t v) {
    if (a < rom_.size()) return;
    auto irq = [&] {
        irqEnabled_ = v & 1;
        if (!irqEnabled_) cpu_->nmi_pending = false;
    };
    auto control = [&](int reg) {  // Scramble, Super Cobra
        if (reg == 1) irq();
        else if (reg == 3) blueBackground_ = v & 1;
        else if (reg == 4) starsEnabled_ = v & 1;
    };
    if (board_ == Board::Frogger) {
        if (a >= 0x8000 && a < 0x8800) ram_[a & 0x7ff] = v;
        else if (a >= 0xa800 && a < 0xb000) vram_[a & 0x3ff] = v;
        else if (a >= 0xb000 && a < 0xb800) obj_[a & 0xff] = v;
        else if (a >= 0xb800 && a < 0xc000) { if ((a & 0x1c) == 0x08) irq(); }
        else if (a >= 0xc000) {
            if (a & 0x1000) konami_->ppiWrite(1, (a >> 1) & 3, v);
            if (a & 0x2000) konami_->ppiWrite(0, (a >> 1) & 3, v);
        }
        return;
    }
    if (board_ == Board::Scramble) {
        if (a < 0x4800) ram_[a & 0x7ff] = v;
        else if (a < 0x5000) vram_[a & 0x3ff] = v;
        else if (a < 0x5800) obj_[a & 0xff] = v;
        else if (a >= 0x6800 && a < 0x7000) control(a & 7);
        else if (a >= 0x8000) {
            if (a & 0x0100) konami_->ppiWrite(0, a & 3, v);
            if (a & 0x0200) konami_->ppiWrite(1, a & 3, v);
        }
        return;
    }
    switch ((a & 0xbfff) >> 11) {
        case 0x8000 >> 11: ram_[a & 0x7ff] = v; break;
        case 0x8800 >> 11: vram_[a & 0x3ff] = v; break;
        case 0x9000 >> 11: obj_[a & 0xff] = v; break;
        case 0x9800 >> 11: konami_->ppiWrite(0, a & 3, v); break;
        case 0xa000 >> 11: konami_->ppiWrite(1, a & 3, v); break;
        case 0xa800 >> 11: control(a & 7); break;
        default: break;
    }
}

// Scramble's stars stand still and twinkle in four phases.
void GalaxianMachine::drawStars() {
    if (!starsEnabled_) return;
    static const std::uint8_t mask[4] = {0x20, 0x08, 0xff, 0xff};
    const int phase = static_cast<int>(blink_) & 3;
    const auto period = static_cast<std::uint32_t>(stars_.size());
    for (int row = 0; row < kHeight; ++row) {
        const int y = row + 16;
        if (phase == 2 && !(y & 2)) continue;
        const std::uint32_t start = static_cast<std::uint32_t>(y) * 512;
        for (int x = 0; x < 256; ++x) {
            if (!((y ^ (x >> 3)) & 1)) continue;
            const std::uint8_t s = stars_[(start + static_cast<std::uint32_t>(x) * 2 + 1) % period];  // the wider of the two
            if ((s & 0x80) && (s & mask[phase])) frame_[static_cast<size_t>(row * kWidth + x)] = starRgb_[s & 0x3f];
        }
    }
}

}  // namespace zen1::galaxian

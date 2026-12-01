// SPDX-License-Identifier: GPL-3.0-or-later
//
// Nintendo Donkey Kong hardware (1981, TKG-04 two-board set): Z80 at
// 3.072 MHz, a 32x32 tile layer with a colour PROM per column, 96 hardware
// sprites copied from work RAM by an Intel 8257 DMA controller, and a sound
// board built around an Intel 8035 that plays the music and the tunes
// through an 8-bit DAC, plus analogue circuits for walking, jumping and
// stomping.
//
// Memory map, sprite and tile rules, palette PROM decoding, the DMA and the
// sound CPU wiring (command latch, port 2 bank select, T0/T1, IRQ, DAC)
// follow MAME's dkong driver (src/mame/nintendo/dkong*.cpp, BSD-3-Clause,
// copyright-holders: Couriersud and others). The 8035 core is Zen1's own
// (i8035.cpp). The three analogue sound circuits (walk, jump, stomp) are not
// simulated component by component: Zen1 synthesises similar sounds.
#include "dkong.hpp"

extern "C" {
#include "z80.h"
}

#include <algorithm>
#include <cmath>

namespace zen1::dkong {

namespace {
constexpr double kZ80Clock = 3'072'000.0;
constexpr int kLines = 264;
constexpr double kCyclesPerLine = 192.0;      // 384 pixel clocks at 6.144 MHz / 2
constexpr double kSndPerZ80 = 400'000.0 / kZ80Clock;  // 8035: 6 MHz / 15 machine cycles
constexpr int kRate = 48000;
constexpr double kPi = 3.14159265358979323846;
}  // namespace

DkongMachine::DkongMachine(const emu::GameInfo& info, emu::RegionMap regions)
    : info_(info), regions_(std::move(regions)) {
    rom_ = regions_["maincpu"];
    rom_.resize(0x5000, 0xff);
    sndRom_ = regions_["soundcpu"];
    sndRom_.resize(0x1800, 0xff);
    colorCodes_.assign(regions_["proms"].begin() + 0x200, regions_["proms"].begin() + 0x300);
    ram_.assign(0xc00, 0);
    spriteRam_.assign(0x400, 0);
    vram_.assign(0x400, 0);
    decodeGfx();
    buildPalette();
    frame_.assign(static_cast<size_t>(kWidth * kHeight), 0);

    snd_.setRom(sndRom_.data(), 0x1000);
    snd_.io.busRead = [this] { return soundTuneRead(0); };
    snd_.io.movxRead = [this](std::uint8_t off) { return soundTuneRead(off); };
    snd_.io.movxWrite = [](std::uint8_t, std::uint8_t) {};  // speech board: not fitted on Donkey Kong
    snd_.io.p1Write = [this](std::uint8_t v) { dac_ = v; };
    snd_.io.p2Read = [this] { return vp2Read(); };
    snd_.io.p2Write = [this](std::uint8_t v) { p2Out_ = v; };
    snd_.io.t0 = [this] { return ((latch6h_ >> 5) & 1) != 0; };
    snd_.io.t1 = [this] { return ((latch6h_ >> 4) & 1) != 0; };

    cpu_ = std::make_unique<::z80>();
    reset();
}

DkongMachine::~DkongMachine() = default;

emu::VideoInfo DkongMachine::video() const {
    return emu::VideoInfo{kWidth, kHeight, 4.0 / 3.0, info_.rotation, 6'144'000.0 / 384.0 / 264.0};
}

void DkongMachine::reset() {
    z80_init(cpu_.get());
    cpu_->userdata = this;
    cpu_->read_byte = [](void* u, std::uint16_t a) { return static_cast<DkongMachine*>(u)->read(a); };
    cpu_->write_byte = [](void* u, std::uint16_t a, std::uint8_t v) { static_cast<DkongMachine*>(u)->write(a, v); };
    cpu_->port_in = [](::z80*, std::uint8_t) -> std::uint8_t { return 0xff; };
    cpu_->port_out = [](::z80*, std::uint8_t, std::uint8_t) {};
    std::fill(ram_.begin(), ram_.end(), 0);
    std::fill(spriteRam_.begin(), spriteRam_.end(), 0);
    std::fill(vram_.begin(), vram_.end(), 0);
    soundCmd_ = 0; latch6h_ = 0;
    nmiMask_ = nmiLine_ = flip_ = false;
    spriteBank_ = paletteBank_ = 0;
    dmaRegs_.fill(0); dmaAddr_.fill(0); dmaFlipFlop_ = false; dmaMode_ = 0;
    dac_ = 0; p2Out_ = 0xff;
    sndCycleAcc_ = sampleAcc_ = 0;
    dacHp_ = dacLp_ = dacPrevIn_ = 0;
    fx_ = Fx{};
    snd_.reset();
    audio_.clear();
}

void DkongMachine::setInput(const emu::CabinetInput& in) {
    // Active high. Upright cabinet: both panels drive the one control set (IN0);
    // IN1 is the cocktail table's second set.
    std::uint8_t i0 = 0, i1 = 0;
    auto bits = [](const emu::PlayerInput& p) {
        std::uint8_t v = 0;
        if (p.right) v |= 0x01;
        if (p.left) v |= 0x02;
        if (p.up) v |= 0x04;
        if (p.down) v |= 0x08;
        if (p.button[0]) v |= 0x10;
        return v;
    };
    i0 = bits(in.player[0]) | bits(in.player[1]);
    i1 = bits(in.player[1]);
    in0_ = i0;
    in1_ = i1;
    std::uint8_t i2 = 0;
    if (in.service) i2 |= 0x01;
    if (in.player[0].start) i2 |= 0x04;
    if (in.player[1].start) i2 |= 0x08;
    if (in.player[0].coin || in.player[1].coin) i2 |= 0x80;
    in2_ = i2;
}

// P2 as the sound CPU sees it: bit 5 comes from the main CPU's sound latch
// (bit 3) and the whole latch is inverted on bit 5 (MAME: dev_vp2).
std::uint8_t DkongMachine::vp2Read() const {
    const std::uint8_t v = static_cast<std::uint8_t>((p2Out_ & ~0x20) | (((latch6h_ >> 3) & 1) << 5));
    return static_cast<std::uint8_t>(v ^ 0x20);
}

// MOVX and BUS reads (dkong_tune_r): P2 bit 6 selects the sound command from
// the main CPU, otherwise a byte of the tune ROM; bits 0-2 pick its 256-byte page.
std::uint8_t DkongMachine::soundTuneRead(std::uint8_t offset) {
    const std::uint8_t page = vp2Read() & 0x47;
    if (page & 0x40) return static_cast<std::uint8_t>((soundCmd_ ^ 0x0f) & 0x0f);  // no speech board: status bits 0
    return sndRom_[0x1000 + static_cast<size_t>(page & 7) * 256 + offset];
}

std::uint8_t DkongMachine::read(std::uint16_t a) {
    if (a < 0x5000) return rom_[a];
    if (a >= 0x6000 && a < 0x6c00) return ram_[a - 0x6000];
    if (a >= 0x7000 && a < 0x7400) return spriteRam_[a - 0x7000];
    if (a >= 0x7400 && a < 0x7800) return vram_[a - 0x7400];
    if (a >= 0x7800 && a < 0x7810) {
        if ((a & 0x0f) == 8) return 0x00;   // 8257 status: no terminal count flags kept
        return dmaRegs_[a & 0x0f];
    }
    if (a == 0x7c00) return in0_;
    if (a == 0x7c80) return in1_;
    if (a == 0x7d00) return static_cast<std::uint8_t>(in2_ | (((p2Out_ >> 4) & 1) << 6));
    if (a == 0x7d80) return dsw0_;
    return 0xff;
}

void DkongMachine::dmaTransfer() {
    // Channel 0 reads, channel 1 writes (memory to memory); the count is the
    // low 14 bits of the terminal count register plus one.
    std::uint16_t src = dmaAddr_[0], dst = dmaAddr_[2];
    int count = (dmaAddr_[1] & 0x3fff) + 1;
    if (src == 0 && dst == 0) { src = 0x6900; dst = 0x7000; count = 0x180; }  // the game programs these; this is its usual setup
    for (int i = 0; i < count; ++i) {
        const std::uint8_t v = read(static_cast<std::uint16_t>(src + i));
        write(static_cast<std::uint16_t>(dst + i), v);
    }
}

void DkongMachine::write(std::uint16_t a, std::uint8_t v) {
    if (a < 0x5000) return;
    if (a >= 0x6000 && a < 0x6c00) { ram_[a - 0x6000] = v; return; }
    if (a >= 0x7000 && a < 0x7400) { spriteRam_[a - 0x7000] = v; return; }
    if (a >= 0x7400 && a < 0x7800) { vram_[a - 0x7400] = v; return; }
    if (a >= 0x7800 && a < 0x7810) {
        const int reg = a & 0x0f;
        dmaRegs_[static_cast<size_t>(reg)] = v;
        if (reg < 8) {   // address and count registers take a low then a high byte
            auto& r = dmaAddr_[static_cast<size_t>(reg)];
            r = dmaFlipFlop_ ? static_cast<std::uint16_t>((r & 0x00ff) | (v << 8)) : static_cast<std::uint16_t>((r & 0xff00) | v);
            dmaFlipFlop_ = !dmaFlipFlop_;
        } else {
            dmaMode_ = v;
            dmaFlipFlop_ = false;
        }
        return;
    }
    if (a == 0x7c00) { soundCmd_ = v; return; }
    if (a >= 0x7d00 && a < 0x7d08) {
        const int bit = a & 7;
        const std::uint8_t before = latch6h_;
        latch6h_ = static_cast<std::uint8_t>((latch6h_ & ~(1 << bit)) | ((v & 1) << bit));
        if (!(before & 1) && (latch6h_ & 1)) fx_.walkT = 0;
        if (!(before & 2) && (latch6h_ & 2)) fx_.jumpT = 0;
        if (!(before & 4) && (latch6h_ & 4)) fx_.stompT = 0;
        return;
    }
    switch (a) {
    case 0x7d80: snd_.setIrq(v != 0); break;           // sound CPU /INT
    case 0x7d81: break;                                // Radarscope grid enable
    case 0x7d82: flip_ = v & 1; break;
    case 0x7d83: spriteBank_ = v & 1; break;
    case 0x7d84:
        nmiMask_ = v & 1;
        if (!nmiMask_) nmiLine_ = false;
        break;
    case 0x7d85: if (v & 1) dmaTransfer(); break;      // /DRQ0 /DRQ1: the transfer takes place at once
    case 0x7d86: case 0x7d87: {
        const int bit = a - 0x7d86;
        paletteBank_ = (paletteBank_ & ~(1 << bit)) | ((v & 1) << bit);
        break;
    }
    default: break;
    }
}

void DkongMachine::decodeGfx() {
    const auto& g = regions_["gfx1"];     // 256 characters: first half is the high bit plane, second half the low
    tiles_.assign(256 * 64, 0);
    for (int c = 0; c < 256; ++c)
        for (int y = 0; y < 8; ++y)
            for (int x = 0; x < 8; ++x) {
                const size_t b = static_cast<size_t>(c * 8 + y);
                const int hi = b < g.size() ? (g[b] >> (7 - x)) & 1 : 0;
                const int lo = b + 0x800 < g.size() ? (g[b + 0x800] >> (7 - x)) & 1 : 0;
                tiles_[static_cast<size_t>(c * 64 + y * 8 + x)] = static_cast<std::uint8_t>(hi << 1 | lo);
            }
    const auto& s = regions_["gfx2"];     // 128 sprites of 16x16: the right half of each row is 0x800 bytes further on
    sprites_.assign(128 * 256, 0);
    for (int n = 0; n < 128; ++n)
        for (int y = 0; y < 16; ++y)
            for (int x = 0; x < 16; ++x) {
                const size_t b = static_cast<size_t>(n * 16 + y) + (x >= 8 ? 0x800 : 0);
                const int lo = b < s.size() ? (s[b] >> (7 - (x & 7))) & 1 : 0;
                const int hi = b + 0x1000 < s.size() ? (s[b + 0x1000] >> (7 - (x & 7))) & 1 : 0;
                sprites_[static_cast<size_t>(n * 256 + y * 16 + x)] = static_cast<std::uint8_t>(hi << 1 | lo);
            }
}

void DkongMachine::buildPalette() {
    // Two PROMs hold inverted resistor-network bits; weights follow the 1k/470/220 ohm
    // networks (red and green 3 bits, blue 2 bits). Colour 0 of every set is true black.
    const auto& p = regions_["proms"];
    static const int w3[3] = {33, 71, 151}, w2[2] = {81, 174};
    for (size_t i = 0; i < 256; ++i) {
        const int k = i < p.size() ? p[i] : 0xff, j = 0x100 + i < p.size() ? p[0x100 + i] : 0xff;
        auto on = [](int v, int bit) { return ((v >> bit) & 1) == 0; };   // inverted
        int r = 0, g = 0, b = 0;
        const bool rb[3] = {on(j, 1), on(j, 2), on(j, 3)};
        const bool gb[3] = {on(k, 2), on(k, 3), on(j, 0)};
        const bool bb[2] = {on(k, 0), on(k, 1)};
        for (int n = 0; n < 3; ++n) { if (rb[n]) r += w3[n]; if (gb[n]) g += w3[n]; }
        for (int n = 0; n < 2; ++n) if (bb[n]) b += w2[n];
        rgb_[i] = (i & 3) == 0 ? 0u : static_cast<std::uint32_t>(r << 16 | g << 8 | b);
    }
}

void DkongMachine::drawSpritesLine(int line) {
    int vf = (line - 1) & 0xff;
    const int vfc = vf ^ (flip_ ? 0xff : 0);
    if (flip_) vf ^= 0xff;
    const int addY = flip_ ? 0xf7 : 0xf9, addX = 0xf7;
    int drawn = 0;
    const size_t base = static_cast<size_t>(spriteBank_) << 9;
    for (size_t offs = base; drawn < 16 && offs < base + 0x200; offs += 4) {
        const int y = spriteRam_[offs];
        if (((y + addY + 1 + vf) & 0xf0) != 0xf0) continue;
        const int code = ((spriteRam_[offs + 1] & 0x7f) + ((spriteRam_[offs + 2] & 0x40) << 1)) & 0x7f;
        const int color = (spriteRam_[offs + 2] & 0x0f) + 16 * paletteBank_;
        bool flipx = spriteRam_[offs + 2] & 0x80;
        const bool flipy = spriteRam_[offs + 1] & 0x80;
        int x = (spriteRam_[offs + 3] + addX + 1) & 0xff;
        if (flip_) { x = (x ^ 0xff) - 15; flipx = !flipx; }
        const int row = (y + addY + 1 + vfc) & 0x0f;
        const int sy = flipy ? 15 - row : row;
        const int outY = line - 16;
        for (int px = 0; px < 16; ++px) {
            const int pen = sprites_[static_cast<size_t>(code * 256 + sy * 16 + (flipx ? 15 - px : px))];
            if (!pen) continue;
            const std::uint32_t c = rgb_[static_cast<size_t>((color * 4 + pen) & 0xff)];
            for (int xx : {x + px, flip_ ? x + px + 256 : x + px - 256})   // real hardware wraps instead of clipping
                if (xx >= 0 && xx < 256) frame_[static_cast<size_t>(outY * kWidth + xx)] = c;
        }
        ++drawn;
    }
}

void DkongMachine::render() {
    for (int line = 16; line < 240; ++line) {
        const int outY = line - 16;
        const int sy = flip_ ? 255 - line : line;
        for (int x = 0; x < 256; ++x) {
            const int sx = flip_ ? 255 - x : x;
            const int index = (sy >> 3) * 32 + (sx >> 3);
            const int code = vram_[static_cast<size_t>(index)];
            const int color = (colorCodes_[static_cast<size_t>(index % 32 + 32 * (index / 32 / 4))] & 0x0f) + 0x10 * paletteBank_;
            const int pen = tiles_[static_cast<size_t>(code * 64 + (sy & 7) * 8 + (sx & 7))];
            frame_[static_cast<size_t>(outY * kWidth + x)] = rgb_[static_cast<size_t>((color * 4 + pen) & 0xff)];
        }
        drawSpritesLine(line);
    }
}

double DkongMachine::mixSample() {
    const double dt = 1.0 / kRate;
    // DAC: AC-coupled, then the board's low-pass filter.
    const double in = dac_ / 255.0;
    dacHp_ = in - dacPrevIn_ + 0.9955 * dacHp_;
    dacPrevIn_ = in;
    dacLp_ += 0.30 * (dacHp_ - dacLp_);
    double out = dacLp_ * 0.9;

    // Walk, jump and stomp: the analogue circuits, approximated.
    fx_.noiseLp += 0.2 * (((fx_.lfsr = (fx_.lfsr >> 1) | ((((fx_.lfsr >> 0) ^ (fx_.lfsr >> 2)) & 1) << 16)) & 1 ? 1.0 : -1.0) - fx_.noiseLp);
    if (fx_.walkT >= 0) {
        const double len = 0.09;
        fx_.walkPh += 140.0 * dt;
        fx_.walkPh -= std::floor(fx_.walkPh);
        out += (fx_.walkPh < 0.5 ? 1.0 : -1.0) * 0.07 * std::max(0.0, 1.0 - fx_.walkT / len);
        if ((fx_.walkT += dt) > len) fx_.walkT = -1;
    }
    if (fx_.jumpT >= 0) {
        const double len = 0.22;
        fx_.jumpPh += (110.0 + 220.0 * (fx_.jumpT / len)) * dt;
        fx_.jumpPh -= std::floor(fx_.jumpPh);
        out += (fx_.jumpPh < 0.5 ? 1.0 : -1.0) * 0.09 * std::max(0.0, 1.0 - fx_.jumpT / len);
        if ((fx_.jumpT += dt) > len) fx_.jumpT = -1;
    }
    if (fx_.stompT >= 0) {
        const double len = 0.35;
        fx_.stompPh += (70.0 - 30.0 * (fx_.stompT / len)) * dt;
        const double env = std::exp(-fx_.stompT / 0.12);
        out += (std::sin(2 * kPi * fx_.stompPh) * 0.25 + fx_.noiseLp * 0.12) * env;
        if ((fx_.stompT += dt) > len) fx_.stompT = -1;
    }
    return out;
}

void DkongMachine::runFrame() {
    ::z80* z = cpu_.get();
    double target = static_cast<double>(z->cyc);
    const double samplesPerCycle = kRate / kZ80Clock;
    double sndDebt = sndCycleAcc_;
    for (int line = 0; line < kLines; ++line) {
        if (line == 240) {   // VBLANK: render, then the NMI when the game has it enabled
            render();
            if (nmiMask_ && !nmiLine_) {
                nmiLine_ = true;
                z80_gen_nmi(z);
            }
        }
        target += kCyclesPerLine;
        while (static_cast<double>(z->cyc) < target) {
            const unsigned long before = z->cyc;
            z80_step(z);
            const double dz = static_cast<double>(z->cyc - before);
            sndDebt += dz * kSndPerZ80;
            while (sndDebt > 0) sndDebt -= snd_.step();
            sampleAcc_ += dz * samplesPerCycle;
            while (sampleAcc_ >= 1.0) {
                sampleAcc_ -= 1.0;
                const auto s = static_cast<std::int16_t>(std::clamp(mixSample() * 24000.0, -32000.0, 32000.0));
                audio_.push_back(s);
                audio_.push_back(s);
            }
        }
    }
    sndCycleAcc_ = sndDebt;
    if (z->cyc > 1'000'000'000UL) z->cyc -= 900'000'000UL;
}

void DkongMachine::takeAudio(std::vector<std::int16_t>& out) {
    out.insert(out.end(), audio_.begin(), audio_.end());
    audio_.clear();
}

// ----------------------------------------------------------------- games

namespace {
using emu::RomLoad;
struct Def {
    emu::GameInfo info;
    std::vector<emu::RomFile> roms;
};

const std::vector<Def>& defs() {
    static const std::vector<Def> d = [] {
        emu::GameInfo g;
        g.set = "dkong"; g.title = "Donkey Kong (US set 1)"; g.year = "1981"; g.manufacturer = "Nintendo of America";
        g.system = "Nintendo Donkey Kong"; g.players = 2; g.buttons = 1; g.rotation = 270; g.joystick = "4-way";
        g.buttonNames = {"Jump"};
        std::vector<Def> v;
        v.push_back({g, {
            {"maincpu", "c_5et_g.bin", 0xba70b88b, 0x0000, 0x1000, RomLoad::Plain},
            {"maincpu", "c_5ct_g.bin", 0x5ec461ec, 0x1000, 0x1000, RomLoad::Plain},
            {"maincpu", "c_5bt_g.bin", 0x1c97d324, 0x2000, 0x1000, RomLoad::Plain},
            {"maincpu", "c_5at_g.bin", 0xb9005ac0, 0x3000, 0x1000, RomLoad::Plain},
            {"soundcpu", "s_3i_b.bin", 0x45a4ed06, 0x0000, 0x0800, RomLoad::Plain},
            {"soundcpu", "s_3i_b.bin", 0x45a4ed06, 0x0800, 0x0800, RomLoad::Plain},   // ROM_RELOAD
            {"soundcpu", "s_3j_b.bin", 0x4743fe92, 0x1000, 0x0800, RomLoad::Plain},
            {"gfx1", "v_5h_b.bin", 0x12c8c95d, 0x0000, 0x0800, RomLoad::Plain},
            {"gfx1", "v_3pt.bin", 0x15e9c5e9, 0x0800, 0x0800, RomLoad::Plain},
            {"gfx2", "l_4m_b.bin", 0x59f8054d, 0x0000, 0x0800, RomLoad::Plain},
            {"gfx2", "l_4n_b.bin", 0x672e4714, 0x0800, 0x0800, RomLoad::Plain},
            {"gfx2", "l_4r_b.bin", 0xfeaa59ee, 0x1000, 0x0800, RomLoad::Plain},
            {"gfx2", "l_4s_b.bin", 0x20f2ef7e, 0x1800, 0x0800, RomLoad::Plain},
            {"proms", "c-2k.bpr", 0xe273ede5, 0x0000, 0x0100, RomLoad::Plain},
            {"proms", "c-2j.bpr", 0xd6412358, 0x0100, 0x0100, RomLoad::Plain},
            {"proms", "v-5e.bpr", 0xb869b8f5, 0x0200, 0x0100, RomLoad::Plain}}});
        return v;
    }();
    return d;
}

const Def* findDef(const std::string& set) {
    for (const auto& d : defs())
        if (d.info.set == set) return &d;
    return nullptr;
}
}  // namespace

std::vector<emu::GameInfo> moduleGames() {
    std::vector<emu::GameInfo> v;
    for (const auto& d : defs()) v.push_back(d.info);
    return v;
}

std::vector<emu::RomFile> moduleRomFiles(const std::string& set) {
    const auto* d = findDef(set);
    return d ? d->roms : std::vector<emu::RomFile>{};
}

std::unique_ptr<emu::Machine> moduleCreate(const std::string& set, const std::filesystem::path& gamesDir,
                                           std::string* error) {
    const auto* d = findDef(set);
    if (!d) return nullptr;
    auto loaded = emu::loadRomSet(gamesDir, d->info.set, d->info.parent,
                                  {{"maincpu", 0x5000, 0xff}, {"soundcpu", 0x1800, 0xff}, {"gfx1", 0x1000},
                                   {"gfx2", 0x2000}, {"proms", 0x300, 0xff}},
                                  d->roms);
    if (!loaded.ok) {
        if (error) {
            *error = "ROM set '" + set + "' is incomplete or a different version. Missing or wrong:";
            for (const auto& m : loaded.missing) *error += "\n  " + m;
        }
        return nullptr;
    }
    return std::make_unique<DkongMachine>(d->info, std::move(loaded.regions));
}

}  // namespace zen1::dkong

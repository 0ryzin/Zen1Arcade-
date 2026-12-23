// SPDX-License-Identifier: GPL-3.0-or-later
//
// Namco Galaxian hardware machine module (see galaxian.cpp).
#pragma once

#include "zen1/emu/games.hpp"
#include "zen1/emu/machine.hpp"
#include "zen1/emu/roms.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

struct z80;

namespace zen1::galaxian {

// Zen1's approximation of the Galaxian analogue sound board.
class Sound {
public:
    void reset();
    void latch(int bit, bool on);   // 0x6800-0x6807: FS1-3, HIT, -, FIRE, VOL1, VOL2
    void lfo(int bit, bool on);     // 0x6004-0x6007: background LFO DAC
    void pitch(std::uint8_t p) { pitch_ = p; }
    double sample();                // one 48 kHz sample, about -1..1

private:
    bool fs_[3] = {false, false, false};
    bool hit_ = false, fire_ = false, vol1_ = false, vol2_ = false;
    int lfoDac_ = 0;
    std::uint8_t pitch_ = 0xff;
    double tonePh_ = 0, lfoPh_ = 0, fsPh_[3] = {0, 0, 0}, firePh_ = 0;
    double hitAmp_ = 0, fireT_ = -1.0, noiseLp_ = 0;
    unsigned lfsr_ = 1;
    int noiseCount_ = 0;
};

// The boards built on Galaxian's video hardware. Konami's add a second Z80 with one or two
// AY-3-8910s and two 8255 port chips.
enum class Board { Galaxian, Frogger, Scramble, SuperCobra };

// Konami's sound section and the two 8255s (galaxian_konami.cpp).
class KonamiIo {
public:
    KonamiIo(Board board, std::vector<std::uint8_t> rom);
    ~KonamiIo();
    void reset();
    void setInputs(std::uint8_t in0, std::uint8_t in1, std::uint8_t in2) { in_ = {in0, in1, in2}; }
    std::uint8_t ppiRead(int chip, int reg);
    void ppiWrite(int chip, int reg, std::uint8_t v);
    void run(double seconds);  // sound CPU and AY chips
    double sample();           // average AY output since the last call, 0..1

    std::uint8_t soundRead(std::uint16_t a);
    void soundWrite(std::uint16_t a, std::uint8_t v);
    std::uint8_t portIn(std::uint8_t port);
    void portOut(std::uint8_t port, std::uint8_t v);

private:
    struct Ay;
    std::uint8_t timer() const;
    void protection(std::uint8_t v);
    Board board_;
    std::vector<std::uint8_t> rom_;
    std::array<std::uint8_t, 0x400> ram_{};
    std::array<std::uint8_t, 3> in_{0xff, 0xff, 0xff};
    struct Ppi { std::array<std::uint8_t, 3> out{}; std::uint8_t control = 0x9b; } ppi_[2];
    std::uint8_t latch_ = 0;
    std::uint32_t protState_ = 0;
    std::uint8_t protResult_ = 0;
    std::unique_ptr<::z80> cpu_;
    std::unique_ptr<Ay> ay_[2];
    double target_ = 0, ayClock_ = 0, sum_ = 0, last_ = 0;
    int count_ = 0;
};

class GalaxianMachine final : public emu::Machine {
public:
    GalaxianMachine(const emu::GameInfo& info, emu::RegionMap regions, std::array<std::uint8_t, 3> ports,
                    Board board = Board::Galaxian);
    ~GalaxianMachine() override;

    emu::VideoInfo video() const override;
    int audioSampleRate() const override { return 48000; }
    void reset() override;
    void setInput(const emu::CabinetInput& in) override;
    void runFrame() override;
    const std::uint32_t* frame() const override { return frame_.data(); }
    bool peekRam(std::uint32_t a, std::uint8_t& v) const override;
    bool pokeRam(std::uint32_t a, std::uint8_t v) override;
    bool displayRam(std::uint32_t a) const override;
    void takeAudio(std::vector<std::int16_t>& out) override;

    std::uint8_t read(std::uint16_t a);
    void write(std::uint16_t a, std::uint8_t v);
    void render();

    static constexpr int kWidth = 256;
    static constexpr int kHeight = 224;

private:
    void decodeGfx();
    std::uint8_t readKonami(std::uint16_t a);
    void writeKonami(std::uint16_t a, std::uint8_t v);
    void drawStars();
    void buildPalette();

    emu::GameInfo info_;
    emu::RegionMap regions_;
    std::array<std::uint8_t, 3> ports_;
    std::vector<std::uint8_t> rom_;
    Board board_ = Board::Galaxian;
    std::unique_ptr<KonamiIo> konami_;
    bool blueBackground_ = false;
    double blink_ = 0;  // Scramble's stars twinkle
    std::array<std::uint8_t, 0x800> ram_{};
    std::array<std::uint8_t, 0x400> vram_{};
    std::array<std::uint8_t, 0x100> obj_{};
    std::uint8_t in0_ = 0, in1_ = 0;
    bool irqEnabled_ = false, starsEnabled_ = false;
    std::uint32_t starOrigin_ = 0;
    std::vector<std::uint8_t> tiles_, sprites_, stars_;
    std::array<std::uint32_t, 32> rgb_{};
    std::array<std::uint32_t, 64> starRgb_{};
    std::vector<std::uint32_t> frame_;
    std::unique_ptr<::z80> cpu_;
    Sound sound_;
    double sampleAcc_ = 0;
    std::vector<std::int16_t> audio_;
};

std::vector<emu::GameInfo> moduleGames();
std::vector<emu::RomFile> moduleRomFiles(const std::string& set);
std::unique_ptr<emu::Machine> moduleCreate(const std::string& set, const std::filesystem::path& gamesDir,
                                           std::string* error);

}  // namespace zen1::galaxian

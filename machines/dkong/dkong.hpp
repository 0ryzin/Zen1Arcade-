// SPDX-License-Identifier: GPL-3.0-or-later
//
// Nintendo Donkey Kong hardware machine module (see dkong.cpp).
#pragma once

#include "dk_analog.hpp"
#include "i8035.hpp"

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

namespace zen1::dkong {

class DkongMachine final : public emu::Machine {
public:
    DkongMachine(const emu::GameInfo& info, emu::RegionMap regions);
    ~DkongMachine() override;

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

    // For tests.
    mcs48::I8035& soundCpu() { return snd_; }
    std::uint8_t dacValue() const { return dac_; }
    const std::vector<std::uint8_t>& videoRam() const { return vram_; }
    const std::vector<std::uint8_t>& workRam() const { return ram_; }

    static constexpr int kWidth = 256;
    static constexpr int kHeight = 224;

private:
    void decodeGfx();
    void buildPalette();
    void render();
    void drawSpritesLine(int line);
    void dmaTransfer();
    std::uint8_t soundTuneRead(std::uint8_t offset);
    std::uint8_t vp2Read() const;
    double mixSample();
    void applyP2(std::uint8_t v);

    emu::GameInfo info_;
    emu::RegionMap regions_;
    std::vector<std::uint8_t> rom_, sndRom_;
    std::vector<std::uint8_t> ram_, spriteRam_, vram_;
    std::uint8_t in0_ = 0, in1_ = 0, in2_ = 0, dsw0_ = 0x80;
    // Hardware latches
    std::uint8_t soundCmd_ = 0, latch6h_ = 0;
    bool nmiMask_ = false, nmiLine_ = false, flip_ = false;
    int spriteBank_ = 0, paletteBank_ = 0;
    std::array<std::uint8_t, 16> dmaRegs_{};
    std::array<std::uint16_t, 8> dmaAddr_{};
    bool dmaFlipFlop_ = false;
    std::uint8_t dmaMode_ = 0;
    // Graphics
    std::vector<std::uint8_t> tiles_, sprites_;
    std::array<std::uint32_t, 256> rgb_{};
    std::vector<std::uint32_t> frame_;
    std::vector<std::uint8_t> colorCodes_;
    std::unique_ptr<::z80> cpu_;
    // Sound: the 8035 plays the music through an 8-bit DAC; walk, jump and
    // stomp are analogue circuits triggered by latch bits (approximated).
    mcs48::I8035 snd_;
    std::uint8_t dac_ = 0, p2Out_ = 0xff;
    double sndCycleAcc_ = 0, sampleAcc_ = 0;
    DkAnalog analog_;   // walk/jump/stomp circuits, DAC path, mixer and amplifier
    std::vector<std::int16_t> audio_;
};

std::vector<emu::GameInfo> moduleGames();
std::vector<emu::RomFile> moduleRomFiles(const std::string& set);
std::unique_ptr<emu::Machine> moduleCreate(const std::string& set, const std::filesystem::path& gamesDir,
                                           std::string* error);

}  // namespace zen1::dkong

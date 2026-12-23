// SPDX-License-Identifier: GPL-3.0-or-later
//
// Namco System 256 games for Zen1's game registry. The machine itself runs on
// Play!'s PS2 core (sys256_core.hpp). A set is the security dongle zip (found
// by its CRCs, any file name) plus the DVD image named in MAME's set, looked
// for next to the zip as MAME keeps it: <folder>/<set>/<disk>.chd.
#include "sys256.hpp"

#include "zen1/log.hpp"

#include "sys256_core.hpp"
#include "zen1/emu/games.hpp"
#include "zen1/emu/roms.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <fstream>
#include <system_error>
#include <unistd.h>

namespace zen1::sys256 {
namespace {

struct Def {
    emu::GameInfo info;
    std::vector<emu::RomFile> dongle;
    std::string dongleFile;
    std::string disk;      // CHD file name
    std::string diskSha1;  // data SHA1 in the CHD header (MAME's DISK_IMAGE SHA1)
    std::string boot;
    int eeNum, eeDen;
};

const std::vector<Def>& defs() {
    static const std::vector<Def> list = [] {
        Def d;
        d.info.set = "superdbz";
        d.info.title = "Super Dragon Ball Z";
        d.info.year = "2005";
        d.info.manufacturer = "Banpresto / Spike";
        d.info.system = "Namco System 256";
        d.info.players = 2;
        d.info.buttons = 4;
        d.info.joystick = "8-way";
        d.info.format = "ZIP (dongle) + DVD image (CHD)";
        // MAME namcops2.cpp, superdbz (DB1 Ver. B); dongle region "key".
        d.dongle = {{"key", "db1verb.ic002", 0xae9aa06d, 0x000000, 0x800000},
                    {"key", "db1verb_spr.ic002", 0xbaae64a1, 0x800000, 0x040000}};
        d.dongleFile = "db1verb.ic002";
        d.disk = "db1.chd";
        d.diskSha1 = "e126319da6a222e81ca3db22439d06e175f2ec88";
        d.boot = "ac0:DBALOAD";  // Play!'s superdbz.arcadedef
        d.eeNum = 4;
        d.eeDen = 3;
        return std::vector<Def>{d};
    }();
    return list;
}

const Def* findDef(const std::string& set) {
    for (const auto& d : defs())
        if (d.info.set == set) return &d;
    return nullptr;
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The zip holding the dongle: by CRC anywhere in Games, else <set>.zip by name.
std::optional<std::filesystem::path> dongleZip(const Def& d, const std::filesystem::path& gamesDir) {
    const auto& idx = emu::crcIndex(gamesDir);
    for (const auto& z : idx.find(d.dongle[0].crc)) {
        const auto other = idx.find(d.dongle[1].crc);
        if (std::find(other.begin(), other.end(), z) != other.end()) return z;
    }
    return emu::findSetZip(gamesDir, d.info.set);
}

// The DVD image: <zip folder>/<set>/<disk>, then <zip folder>/<disk>, then anywhere in Games.
std::optional<std::filesystem::path> diskImage(const Def& d, const std::filesystem::path& gamesDir,
                                               const std::optional<std::filesystem::path>& zip) {
    namespace fs = std::filesystem;
    std::error_code ec;
    auto findIn = [&](const fs::path& dir) -> std::optional<fs::path> {
        if (!fs::is_directory(dir, ec)) return std::nullopt;
        for (const auto& e : fs::directory_iterator(dir, ec))
            if (e.is_regular_file(ec) && lower(e.path().filename().string()) == d.disk) return e.path();
        return std::nullopt;
    };
    if (zip) {
        const auto base = zip->parent_path();
        for (const auto& e : fs::directory_iterator(base, ec))
            if (e.is_directory(ec) && lower(e.path().filename().string()) == d.info.set)
                if (auto p = findIn(e.path())) return p;
        if (auto p = findIn(base)) return p;
    }
    for (auto it = fs::recursive_directory_iterator(gamesDir, fs::directory_options::skip_permission_denied, ec);
         it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (it->is_regular_file(ec) && lower(it->path().filename().string()) == d.disk) return it->path();
    }
    return std::nullopt;
}

// SHA1 of the image's data, from a CHD v5 header (bytes 84-103).
std::string chdSha1(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    std::array<unsigned char, 124> h{};
    if (!f.read(reinterpret_cast<char*>(h.data()), h.size())) return {};
    if (std::string(reinterpret_cast<const char*>(h.data()), 8) != "MComprHD") return {};
    if (h[12] != 0 || h[13] != 0 || h[14] != 0 || h[15] != 5) return "not-v5";
    std::string s;
    char b[3];
    for (int i = 84; i < 104; ++i) {
        std::snprintf(b, sizeof b, "%02x", h[static_cast<size_t>(i)]);
        s += b;
    }
    return s;
}

}  // namespace

std::vector<emu::GameInfo> moduleGames() {
    std::vector<emu::GameInfo> v;
    for (const auto& d : defs()) v.push_back(d.info);
    return v;
}

std::vector<emu::RomFile> moduleRomFiles(const std::string& set) {
    const auto* d = findDef(set);
    return d ? d->dongle : std::vector<emu::RomFile>{};
}

std::vector<std::string> moduleMissing(const std::string& set, const std::filesystem::path& gamesDir) {
    const auto* d = findDef(set);
    if (!d) return {};
    std::vector<std::string> missing;
    const auto zip = dongleZip(*d, gamesDir);
    if (!zip) {
        for (const auto& f : d->dongle) {
            char crc[16];
            std::snprintf(crc, sizeof crc, "%08x", f.crc);
            missing.push_back(std::string(f.name) + " (" + crc + ")");
        }
    }
    const auto disk = diskImage(*d, gamesDir, zip);
    if (!disk) missing.push_back(d->info.set + "/" + d->disk + " (DVD image)");
    else if (chdSha1(*disk) != d->diskSha1) missing.push_back(d->disk + " (a different DVD image: SHA1 does not match)");
    return missing;
}

std::unique_ptr<emu::Machine> moduleCreate(const std::string& set, const std::filesystem::path& gamesDir,
                                           std::string* error) {
    namespace fs = std::filesystem;
    const auto* d = findDef(set);
    if (!d) return nullptr;
    const auto missing = moduleMissing(set, gamesDir);
    if (!missing.empty()) {
        if (error) {
            *error = "missing for " + d->info.title + ":";
            for (const auto& m : missing) *error += " " + m + ";";
        }
        return nullptr;
    }
    const auto zip = dongleZip(*d, gamesDir);
    const auto disk = diskImage(*d, gamesDir, zip);
    // Play!'s arcade driver wants <dir>/<set>.zip and <dir>/<set>/<disk>: link the
    // user's files (whatever their names) into a private folder of that shape.
    std::error_code ec;
    const fs::path stage = fs::temp_directory_path(ec) / ("zen1-sys256-" + std::to_string(::getpid()));
    fs::remove_all(stage, ec);
    fs::create_directories(stage / d->info.set, ec);
    fs::create_symlink(fs::absolute(*zip, ec), stage / (d->info.set + ".zip"), ec);
    if (!ec) fs::create_symlink(fs::absolute(*disk, ec), stage / d->info.set / d->disk, ec);
    if (ec) {
        if (error) *error = "cannot prepare the System 256 files: " + ec.message();
        return nullptr;
    }
    CoreConfig cfg;
    cfg.romDir = stage;
    cfg.set = d->info.set;
    cfg.title = d->info.title;
    cfg.dongleFile = d->dongleFile;
    cfg.cdvdFile = d->disk;
    cfg.boot = d->boot;
    cfg.eeScaleNum = d->eeNum;
    cfg.eeScaleDen = d->eeDen;
    // The arcade game's own backup RAM. Not part of the high score resets, so not in HighScores/, where version
    // 0.6.0 of 23 December 2026 kept it: that one is moved back unless there is an older one here.
    const fs::path savesDir = fs::absolute(gamesDir, ec).parent_path() / "Saves";
    cfg.settingsDir = savesDir / "System256";
    if (!fs::exists(cfg.settingsDir, ec) && fs::exists(savesDir / "HighScores" / "System256", ec))
        fs::rename(savesDir / "HighScores" / "System256", cfg.settingsDir, ec);
    cfg.log = [](const std::string& m) { zen1::log::warn(m); };
    return createCore(cfg, error);
}

std::unique_ptr<emu::Machine> createPs2Disc(const std::filesystem::path& image, const std::filesystem::path& saves,
                                            const std::array<emu::ps2::Profile, 2>& pads, std::string* error) {
    namespace fs = std::filesystem;
    std::string why;
    const auto disc = emu::ps2::readDisc(image, &why);
    if (!disc) {
        if (error) *error = why;
        return nullptr;
    }
    std::error_code ec;
    CoreConfig cfg;
    cfg.discImage = fs::absolute(image, ec);
    cfg.title = disc->serial.empty() ? image.stem().string() : disc->serial;
    // The disc's own video mode. A PAL game that offers 60 Hz (PAL60) in its menu should be left
    // at 50 Hz: Zen1 paces the core by this rate.
    cfg.refreshHz = disc->videoMode == "PAL" ? 50.0 : 59.94;
    cfg.settingsDir = saves / "PS2";
    cfg.memoryCardDir = saves / "PS2" / "MemoryCards";
    cfg.pads = pads;
    cfg.log = [](const std::string& m) { zen1::log::warn(m); };
    return createCore(cfg, error);
}

}  // namespace zen1::sys256

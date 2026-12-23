// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/high_scores.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <system_error>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace zen1::scores {
namespace {

constexpr char kMagic[7] = {'Z', '1', 'H', 'I', 0, 0, 0};  // then the version byte
constexpr std::size_t kHeader1 = 16;                          // version 1: magic, length, checksum of the scores

std::uint32_t checksum(const std::uint8_t* p, std::size_t n) {  // FNV-1a
    std::uint32_t h = 2166136261u;
    for (std::size_t i = 0; i < n; ++i) h = (h ^ p[i]) * 16777619u;
    return h;
}
void put32(std::vector<std::uint8_t>& v, std::uint32_t x) {
    for (int s = 0; s < 32; s += 8) v.push_back(static_cast<std::uint8_t>(x >> s));
}
std::uint32_t get32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
}
// A set name is a file name: nothing that could leave the folder.
bool safeName(const std::string& set) {
    return !set.empty() && std::all_of(set.begin(), set.end(), [](unsigned char c) { return std::isalnum(c) || c == '_' || c == '-'; });
}
fs::path withSuffix(fs::path p, const char* s) { return p += s; }
bool removeIfThere(const fs::path& p) {
    std::error_code ec;
    fs::remove(p, ec);
    return !ec;
}

}  // namespace

fs::path directory(const fs::path& savesDir) { return savesDir / "HighScores"; }
fs::path tableFile(const fs::path& savesDir, const std::string& set) { return directory(savesDir) / (set + ".hi"); }
fs::path memoryFile(const fs::path& savesDir, const std::string& set) { return directory(savesDir) / (set + ".nv"); }
fs::path cleanFile(const fs::path& savesDir, const std::string& set) { return directory(savesDir) / (set + ".clean"); }
fs::path factoryFile(fs::path table) { return table.replace_extension(".factory"); }
fs::path resetMark(const fs::path& savesDir, const std::string& set) { return directory(savesDir) / (set + ".reset"); }
fs::path atomiswaveSram(const fs::path& savesDir, const std::string& set) {
    return directory(savesDir) / "Atomiswave" / "reicast" / (set + ".zip.nvmem");
}

bool writeFileSafely(const fs::path& file, const std::vector<std::uint8_t>& data) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path tmp = file;
#ifndef _WIN32
    tmp += "." + std::to_string(::getpid()) + ".tmp";  // two processes never share a half-written file
#else
    tmp += ".tmp";
#endif
    std::FILE* f = std::fopen(tmp.string().c_str(), "wb");
    if (!f) return false;
    bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = std::fflush(f) == 0 && ok;
#ifndef _WIN32
    ok = ::fsync(::fileno(f)) == 0 && ok;
#endif
    ok = std::fclose(f) == 0 && ok;
    if (ok) fs::rename(tmp, file, ec);
    if (!ok || ec) {
        std::error_code ignored;
        fs::remove(tmp, ignored);
        return false;
    }
    return true;
}

namespace {
std::future<void>& background() {
    static std::future<void> f;
    return f;
}
}  // namespace

bool inBackground(std::function<void()> work) {
    auto& f = background();
    if (f.valid() && f.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    f = std::async(std::launch::async, std::move(work));
    return true;
}
void finishBackground() {
    if (background().valid()) background().wait();
}

std::vector<std::uint8_t> readFile(const fs::path& file) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return {};
    return {(std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>()};
}

// Version 2: magic + 2, checksum of the rest, block count, blocks, factory flag, scores, factory table.
bool writeTable(const fs::path& file, const Table& t) {
    std::vector<std::uint8_t> body;
    put32(body, static_cast<std::uint32_t>(t.where.size()));
    for (const auto& b : t.where) {
        put32(body, b.address);
        put32(body, b.length);
    }
    const bool factory = t.factory.size() == t.scores.size();
    put32(body, static_cast<std::uint32_t>(t.scores.size()));
    put32(body, factory ? 1 : 0);
    body.insert(body.end(), t.scores.begin(), t.scores.end());
    if (factory) body.insert(body.end(), t.factory.begin(), t.factory.end());
    std::vector<std::uint8_t> v(std::begin(kMagic), std::end(kMagic));
    v.push_back(2);
    put32(v, checksum(body.data(), body.size()));
    v.insert(v.end(), body.begin(), body.end());
    std::error_code ec;
    if (file.extension() == ".hi" && fs::exists(file, ec)) fs::copy_file(file, withSuffix(file, ".bak"), fs::copy_options::overwrite_existing, ec);
    return writeFileSafely(file, v);
}

namespace {
std::optional<Table> parse(const std::vector<std::uint8_t>& v) {
    if (v.size() < 12 || std::memcmp(v.data(), kMagic, sizeof kMagic) != 0) return std::nullopt;
    Table t;
    if (v[7] == 1) {
        if (v.size() < kHeader1 || v.size() - kHeader1 != get32(&v[8]) || get32(&v[12]) != checksum(v.data() + kHeader1, v.size() - kHeader1))
            return std::nullopt;
        t.scores.assign(v.begin() + static_cast<long>(kHeader1), v.end());
        return t;
    }
    if (v[7] != 2 || get32(&v[8]) != checksum(v.data() + 12, v.size() - 12)) return std::nullopt;
    std::size_t at = 12;
    const auto next = [&](std::uint32_t& x) {
        if (v.size() - at < 4) return false;
        x = get32(&v[at]);
        at += 4;
        return true;
    };
    std::uint32_t blocks = 0, size = 0, factory = 0;
    if (!next(blocks) || blocks > 4096) return std::nullopt;
    std::uint64_t total = 0;
    for (std::uint32_t i = 0; i < blocks; ++i) {
        Block b{};
        if (!next(b.address) || !next(b.length)) return std::nullopt;
        total += b.length;
        t.where.push_back(b);
    }
    if (!next(size) || !next(factory) || total != size || v.size() - at != std::uint64_t(size) * (factory ? 2 : 1)) return std::nullopt;
    const auto from = v.begin() + static_cast<long>(at);
    t.scores.assign(from, from + static_cast<long>(size));
    if (factory) t.factory.assign(from + static_cast<long>(size), v.end());
    return t;
}

// The bytes of `data` (laid out as `from`) for the blocks `to`; nothing when one is not covered.
std::vector<std::uint8_t> convert(const std::vector<std::uint8_t>& data, const std::vector<Block>& from, const std::vector<Block>& to) {
    std::vector<std::uint8_t> out;
    for (const auto& b : to)
        for (std::uint32_t i = 0; i < b.length; ++i) {
            std::size_t at = 0;
            bool found = false;
            for (const auto& f : from) {
                if (b.address + i >= f.address && b.address + i < f.address + f.length) {
                    out.push_back(data[at + (b.address + i - f.address)]);
                    found = true;
                    break;
                }
                at += f.length;
            }
            if (!found) return {};
        }
    return out;
}
}  // namespace

std::optional<Table> readTable(const fs::path& file, const std::vector<Block>& where) {
    std::size_t size = 0;
    for (const auto& b : where) size += b.length;
    std::error_code ec;
    for (const auto& f : {file, withSuffix(file, ".bak")}) {
        const auto v = readFile(f);
        if (v.empty() && !fs::exists(f, ec)) {
            if (f == file && !fs::exists(withSuffix(file, ".damaged"), ec)) return std::nullopt;  // never saved
            continue;
        }
        auto t = parse(v);
        if (!t) {
            fs::rename(f, withSuffix(f, ".damaged"), ec);
            continue;
        }
        // Version 1 (one build, 23 December 2026) kept the factory scores in with the played ones and did not say which
        // memory it was: high scores start clean once, and the file is set aside.
        if (t->where == where) return t;
        if (!t->where.empty()) {
            const auto scores = convert(t->scores, t->where, where);
            if (scores.size() == size) return Table{where, scores, convert(t->factory, t->factory.empty() ? std::vector<Block>{} : t->where, where)};
        }
        fs::rename(f, withSuffix(f, ".previous"), ec);
    }
    return std::nullopt;
}

std::optional<std::size_t> neoGeoBlock(const std::vector<std::uint8_t>& d) {
    // 0x10 "BACKUP RAM OK !"; 0x124: eight slots of NGH number and block number; 0x320: eight 4 KB blocks.
    if (d.size() < 0x10000 || std::memcmp(&d[0x10], "BACKUP RAM OK !", 15) != 0) return std::nullopt;
    for (std::size_t i = 0; i < 8; ++i) {
        const std::size_t at = 0x124 + 4 * i;
        const unsigned ngh = d[at] << 8 | d[at + 1], block = d[at + 2] << 8 | d[at + 3];
        if (ngh != 0 && block < 8) return 0x320 + block * kNeoGeoBlock;
    }
    return std::nullopt;
}

bool cleanNeoGeo(std::vector<std::uint8_t>& ram, const std::vector<std::uint8_t>& clean) {
    const auto at = neoGeoBlock(ram);
    if (!at || clean.size() != kNeoGeoBlock) return false;
    std::copy(clean.begin(), clean.end(), ram.begin() + static_cast<long>(*at));
    return true;
}

bool cleanAtomiswave(const std::string& set, std::uint8_t* d, std::size_t size) {
    // Metal Slug 6 writes everything twice, in turn. Two headers (0x20, 0x80): CRC-32s of the operator settings
    // (+0x18) and of the two score banks (+0x1c, +0x20; 0 = not written yet), then the header's own CRC (+0x44)
    // and a sequence number (+0x48). The game uses the newest header that is right, else its built-in ranking.
    // In a bank, for each of the two modes (0x1af bytes): a byte, fifty scores for the chart (4 bytes of BCD, one
    // more), then the ranking: twenty records of score (4 bytes, BCD), name (3), character, 0.
    if (set != "mslug6" || size < 0x2800) return false;
    constexpr std::size_t kHeader[2] = {0x20, 0x80}, kBankCrc[2] = {0x1c, 0x20}, kHeaderCrc = 0x44, kSequence = 0x48;
    constexpr std::size_t kBank[2] = {0x204a, 0x23a8}, kLength = 0x35e, kMode = 0x1af;
    constexpr std::size_t kChart = 50, kPoint = 5, kRecords = 20, kRecord = 9;
    const auto crc = [&](std::size_t from, std::size_t length) {
        std::uint32_t c = ~0u;
        for (std::size_t i = from; i < from + length; ++i) {
            c ^= d[i];
            for (int k = 0; k < 8; ++k) c = c & 1 ? (c >> 1) ^ 0xedb88320u : c >> 1;
        }
        return ~c;
    };
    const auto put = [&](std::size_t at, std::uint32_t v) {
        for (std::size_t i = 0; i < 4; ++i) d[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
    };
    bool good[2];
    int newest = -1;
    for (int h = 0; h < 2; ++h) {
        good[h] = get32(d + kHeader[h] + kHeaderCrc) == crc(kHeader[h], kHeaderCrc);
        if (good[h] && (newest < 0 || get32(d + kHeader[h] + kSequence) > get32(d + kHeader[newest] + kSequence))) newest = h;
    }
    if (newest < 0) return false;  // not set up yet, or another layout: nothing is touched
    int from = -1;
    for (int b = 0; b < 2; ++b)
        if (const auto want = get32(d + kHeader[newest] + kBankCrc[b]); want != 0 && want == crc(kBank[b], kLength)) from = b;
    if (from < 0) return false;
    std::copy_n(d + kBank[from], kLength, d + kBank[1 - from]);
    for (const std::size_t bank : kBank)
        for (std::size_t mode = 0; mode < 2; ++mode) {
            auto* r = d + bank + mode * kMode + 1;
            for (std::size_t i = 0; i < kChart; ++i, r += kPoint) std::fill(r, r + 4, std::uint8_t(0));
            for (std::size_t i = 0; i < kRecords; ++i, r += kRecord) {
                std::fill(r, r + 4, std::uint8_t(0));
                std::fill(r + 4, r + 7, std::uint8_t('A'));
            }
        }
    const std::uint32_t now = crc(kBank[0], kLength);
    for (int h = 0; h < 2; ++h) {
        if (!good[h]) continue;
        for (const std::size_t at : kBankCrc)
            if (get32(d + kHeader[h] + at) != 0) put(kHeader[h] + at, now);
        put(kHeader[h] + kHeaderCrc, crc(kHeader[h], kHeaderCrc));
    }
    return true;
}

bool reset(const fs::path& savesDir, const std::string& set) {
    if (!safeName(set)) return false;
    std::error_code ec;
    bool ok = true;
    const auto table = tableFile(savesDir, set);
    for (const char* s : {"", ".bak", ".damaged", ".previous"}) ok = removeIfThere(withSuffix(table, s)) && ok;
    // Battery memory: only the scores in it go. A CPS EEPROM holds operator settings, not scores.
    if (auto ram = readFile(memoryFile(savesDir, set)); neoGeoBlock(ram)) {
        const auto clean = readFile(cleanFile(savesDir, set));
        if (cleanNeoGeo(ram, clean)) ok = writeFileSafely(memoryFile(savesDir, set), ram) && ok;
        else ok = writeFileSafely(resetMark(savesDir, set), {'r'}) && ok;  // the engine finds the clean block out first
    }
    removeIfThere(withSuffix(memoryFile(savesDir, set), ".previous"));
    removeIfThere(withSuffix(atomiswaveSram(savesDir, set), ".previous"));
    if (auto sram = readFile(atomiswaveSram(savesDir, set)); !sram.empty())
        ok = cleanAtomiswave(set, sram.data(), sram.size()) && writeFileSafely(atomiswaveSram(savesDir, set), sram) && ok;
    return ok;
}

bool resetAll(const fs::path& savesDir) {
    std::vector<std::string> sets;
    std::error_code ec;
    const auto add = [&](const fs::path& dir) {
        for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            if (!it->is_regular_file(ec)) continue;
            const auto name = it->path().filename().string();
            const auto set = name.substr(0, name.find('.'));
            if (safeName(set) && std::find(sets.begin(), sets.end(), set) == sets.end()) sets.push_back(set);
        }
    };
    add(directory(savesDir));
    add(directory(savesDir) / "Atomiswave" / "reicast");
    bool ok = true;
    for (const auto& s : sets) ok = reset(savesDir, s) && ok;
    return ok;
}

}  // namespace zen1::scores

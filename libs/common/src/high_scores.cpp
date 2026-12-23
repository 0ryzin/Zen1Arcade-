// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/high_scores.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <system_error>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace zen1::scores {
namespace {

constexpr char kMagic[8] = {'Z', '1', 'H', 'I', 0, 0, 0, 1};
constexpr std::size_t kHeader = 16;  // magic, length, checksum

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
bool removeIfThere(const fs::path& p) {
    std::error_code ec;
    fs::remove(p, ec);
    return !ec;
}

}  // namespace

fs::path directory(const fs::path& savesDir) { return savesDir / "HighScores"; }
fs::path tableFile(const fs::path& savesDir, const std::string& set) { return directory(savesDir) / (set + ".hi"); }
fs::path memoryFile(const fs::path& savesDir, const std::string& set) { return directory(savesDir) / (set + ".nv"); }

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

bool writeTable(const fs::path& file, const std::vector<std::uint8_t>& table) {
    std::vector<std::uint8_t> v(std::begin(kMagic), std::end(kMagic));
    put32(v, static_cast<std::uint32_t>(table.size()));
    put32(v, checksum(table.data(), table.size()));
    v.insert(v.end(), table.begin(), table.end());
    return writeFileSafely(file, v);
}

std::optional<std::vector<std::uint8_t>> readTable(const fs::path& file, std::size_t size) {
    std::ifstream f(file, std::ios::binary);
    if (!f) return std::nullopt;
    const std::vector<std::uint8_t> v((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();
    if (v.size() == kHeader + size && std::memcmp(v.data(), kMagic, sizeof kMagic) == 0 && get32(&v[8]) == size &&
        get32(&v[12]) == checksum(v.data() + kHeader, size))
        return std::vector<std::uint8_t>(v.begin() + static_cast<long>(kHeader), v.end());
    std::error_code ec;
    fs::path aside = file;
    aside += ".damaged";
    fs::rename(file, aside, ec);
    return std::nullopt;
}

bool reset(const fs::path& savesDir, const std::string& set) {
    if (!safeName(set)) return false;
    bool ok = removeIfThere(tableFile(savesDir, set));
    ok = removeIfThere(memoryFile(savesDir, set)) && ok;
    // The boards that keep their own files name them after the set.
    std::vector<fs::path> own;
    std::error_code ec;
    for (const char* board : {"Atomiswave", "System256/arcadesaves"})
        for (auto it = fs::recursive_directory_iterator(directory(savesDir) / board, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
            if (it->is_regular_file(ec) && it->path().filename().string().rfind(set + ".", 0) == 0) own.push_back(it->path());
    for (const auto& p : own) ok = removeIfThere(p) && ok;
    return ok;
}

bool resetAll(const fs::path& savesDir) {
    std::error_code ec;
    fs::remove_all(directory(savesDir), ec);
    return !ec;
}

}  // namespace zen1::scores

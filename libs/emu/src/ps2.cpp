// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/emu/ps2.hpp"

#include "zen1/settings.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace zen1::emu::ps2 {

namespace {

constexpr std::size_t kSector = 2048;

std::uint32_t le32(const unsigned char* p) {
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
}

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\0' || std::isspace(static_cast<unsigned char>(s.back())))) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool readAt(std::ifstream& f, std::uint64_t offset, unsigned char* out, std::size_t n) {
    f.clear();
    f.seekg(static_cast<std::streamoff>(offset));
    f.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(n));
    return static_cast<std::size_t>(f.gcount()) == n;
}

// "cdrom0:\SLES_541.61;1" -> "SLES_541.61"
std::string bootFileOf(const std::string& boot2) {
    std::string s = boot2;
    if (auto c = s.find(':'); c != std::string::npos) s = s.substr(c + 1);
    while (!s.empty() && (s.front() == '\\' || s.front() == '/')) s.erase(s.begin());
    if (auto b = s.find_last_of("\\/"); b != std::string::npos) s = s.substr(b + 1);
    if (auto v = s.find(';'); v != std::string::npos) s = s.substr(0, v);
    return trim(s);
}

// "SLES_541.61" -> "SLES-54161"
std::string serialOf(const std::string& bootFile) {
    if (bootFile.size() != 11 || bootFile[4] != '_' || bootFile[8] != '.') return {};
    for (int i = 0; i < 4; ++i)
        if (!std::isalpha(static_cast<unsigned char>(bootFile[i]))) return {};
    std::string digits = bootFile.substr(5, 3) + bootFile.substr(9, 2);
    for (char c : digits)
        if (!std::isdigit(static_cast<unsigned char>(c))) return {};
    std::string prefix = bootFile.substr(0, 4);
    for (auto& c : prefix) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return prefix + "-" + digits;
}

const KnownDisc kDiscs[] = {
    // Verified against a user's disc image: SYSTEM.CNF BOOT2 = cdrom0:\SLES_541.61;1, VMODE = PAL.
    {"SLES-54161", "Super Dragon Ball Z", "2006", "Namco Bandai Games (Crafts & Meister)", "Europe"},
};

const char* const kPadKeys[kPadCount] = {"",   "cross", "circle", "square", "triangle", "l1",    "l2",
                                         "r1", "r2",    "l3",     "r3",     "select",   "start"};
const char* const kPadLabels[kPadCount] = {"-",  "CROSS", "CIRCLE", "SQUARE", "TRIANGLE", "L1",   "L2",
                                           "R1", "R2",    "L3",     "R3",     "SELECT",   "START"};

}  // namespace

std::optional<DiscInfo> readDisc(const std::filesystem::path& image, std::string* error) {
    auto fail = [&](const std::string& why) -> std::optional<DiscInfo> {
        if (error) *error = why;
        return std::nullopt;
    };
    std::ifstream f(image, std::ios::binary);
    if (!f) return fail("cannot open " + image.filename().string());
    unsigned char pvd[kSector];
    if (!readAt(f, 16 * kSector, pvd, kSector) || pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0)
        return fail(image.filename().string() + " is not an ISO 9660 disc image");
    DiscInfo info;
    info.volumeId = trim(std::string(reinterpret_cast<const char*>(pvd + 40), 32));
    // Root directory record at offset 156: extent (LBA) at +2, length at +10.
    const std::uint32_t rootLba = le32(pvd + 156 + 2), rootLen = le32(pvd + 156 + 10);
    if (rootLen == 0 || rootLen > 1024 * 1024) return fail("unreadable root directory");
    std::vector<unsigned char> dir(rootLen);
    if (!readAt(f, std::uint64_t(rootLba) * kSector, dir.data(), dir.size())) return fail("unreadable root directory");
    for (std::size_t i = 0; i < dir.size();) {
        const unsigned len = dir[i];
        if (len == 0) {  // records do not cross sectors: skip to the next one
            i = (i / kSector + 1) * kSector;
            continue;
        }
        if (i + 33 > dir.size() || i + len > dir.size()) break;
        const unsigned nameLen = dir[i + 32];
        std::string name(reinterpret_cast<const char*>(&dir[i + 33]), std::min<std::size_t>(nameLen, len - 33));
        if (auto v = name.find(';'); v != std::string::npos) name = name.substr(0, v);
        if (lower(name) == "system.cnf") {
            const std::uint32_t lba = le32(&dir[i + 2]), size = le32(&dir[i + 10]);
            if (size == 0 || size > 64 * 1024) return fail("SYSTEM.CNF has an unexpected size");
            std::string text(size, '\0');
            if (!readAt(f, std::uint64_t(lba) * kSector, reinterpret_cast<unsigned char*>(text.data()), size))
                return fail("unreadable SYSTEM.CNF");
            std::size_t pos = 0;
            while (pos < text.size()) {
                std::size_t end = text.find('\n', pos);
                if (end == std::string::npos) end = text.size();
                const std::string line = text.substr(pos, end - pos);
                pos = end + 1;
                const auto eq = line.find('=');
                if (eq == std::string::npos) continue;
                const std::string key = lower(trim(line.substr(0, eq))), value = trim(line.substr(eq + 1));
                if (key == "boot2") info.bootFile = bootFileOf(value);
                else if (key == "vmode") info.videoMode = value;
            }
            if (info.bootFile.empty())
                return fail("SYSTEM.CNF has no BOOT2 line (a PlayStation 1 disc, or not a PlayStation disc)");
            info.serial = serialOf(info.bootFile);
            return info;
        }
        i += len;
    }
    return fail(image.filename().string() + " has no SYSTEM.CNF: not a PlayStation 2 disc");
}

const KnownDisc* findKnownDisc(const std::string& serial) {
    for (const auto& d : kDiscs)
        if (serial == d.serial) return &d;
    return nullptr;
}

const char* padKey(Pad p) { return kPadKeys[static_cast<size_t>(p)]; }
const char* padLabel(Pad p) { return kPadLabels[static_cast<size_t>(p)]; }
std::optional<Pad> padFromKey(const std::string& key) {
    const std::string k = lower(trim(key));
    if (k == "none" || k == "-") return Pad::None;
    for (int i = 1; i < kPadCount; ++i)
        if (k == kPadKeys[i]) return static_cast<Pad>(i);
    return std::nullopt;
}

Profile defaultProfile() {
    Profile p;
    // Top row (LP MP HP): Square Triangle R1. Bottom row (LK MK HK): Cross Circle R2.
    p.button = {Pad::Square, Pad::Triangle, Pad::R1, Pad::Cross, Pad::Circle, Pad::R2};
    p.combos = {{{1, 4}, Pad::L1}, {{2, 5}, Pad::L2}};
    return p;
}

Profile defaultProfileFor(const std::string& serial) {
    Profile p = defaultProfile();
    if (serial == "SLES-54161") {
        // Super Dragon Ball Z: light attack Square, heavy attack Triangle, light dash attack R1 /
        // block Cross, jump-fly Circle, heavy dash attack R2. Throw is the game's own Square +
        // Triangle (buttons 1+2), so no combination takes those two. Dash without attacking (L2):
        // both dash-attack buttons, 3+6. L1 (also throw) has no combination by default.
        p.combos = {{{2, 5}, Pad::L2}};
    }
    return p;
}

std::string combosToString(const std::vector<Combo>& c) {
    std::string s;
    for (const auto& x : c) {
        if (!s.empty()) s += ", ";
        s += "b" + std::to_string(x.buttons[0] + 1) + "+b" + std::to_string(x.buttons[1] + 1) + "=" + padKey(x.output);
    }
    return s;
}

std::optional<std::vector<Combo>> combosFromString(const std::string& text) {
    std::vector<Combo> out;
    std::size_t pos = 0;
    const std::string t = lower(text);
    while (pos <= t.size()) {
        std::size_t end = t.find(',', pos);
        if (end == std::string::npos) end = t.size();
        std::string item;
        for (char c : t.substr(pos, end - pos))
            if (!std::isspace(static_cast<unsigned char>(c))) item += c;
        pos = end + 1;
        if (item.empty()) {
            if (end == t.size()) break;
            continue;
        }
        // bX+bY=pad
        int a = 0, b = 0;
        char padName[16] = {};
        if (std::sscanf(item.c_str(), "b%d+b%d=%15s", &a, &b, padName) != 3) return std::nullopt;
        const auto pad = padFromKey(padName);
        if (a < 1 || a > 6 || b < 1 || b > 6 || a == b || !pad || *pad == Pad::None) return std::nullopt;
        out.push_back({{a - 1, b - 1}, *pad});
        if (end == t.size()) break;
    }
    return out;
}

void applySettings(Profile& p, const Settings& s, int player, std::vector<std::string>* problems) {
    const std::string own = "ps2.p" + std::to_string(player + 1) + "_";
    std::string used;  // the key a value came from, for messages
    auto value = [&](const std::string& key) -> std::optional<std::string> {
        for (const std::string& k : {own + key, "ps2." + key})
            if (s.has(k)) {
                used = k;
                return s.getString(k);
            }
        return std::nullopt;
    };
    for (int b = 0; b < 6; ++b) {
        const std::string key = "b" + std::to_string(b + 1);
        if (const auto v = value(key)) {
            if (const auto pad = padFromKey(*v)) p.button[static_cast<size_t>(b)] = *pad;
            else if (problems) problems->push_back(used + " = \"" + *v + "\" is not a PS2 button");
        }
    }
    if (s.has("ps2.combo_window")) {
        const long long w = s.getInt("ps2.combo_window", p.comboWindow);
        if (w >= 0 && w <= 30) p.comboWindow = static_cast<int>(w);
        else if (problems) problems->push_back("ps2.combo_window must be 0-30 frames");
    }
    if (const auto v = value("combos")) {
        if (const auto c = combosFromString(*v)) p.combos = *c;
        else if (problems) problems->push_back(used + " = \"" + *v + "\" is not of the form b3+b6=l2, ...");
    }
}

PadState Translator::step(const PlayerInput& in) {
    // A new press waits only if a combination could still form: its partner is up, or waiting too.
    auto canCombine = [&](size_t i) {
        for (const auto& c : p_.combos) {
            const auto a = static_cast<size_t>(c.buttons[0]), b = static_cast<size_t>(c.buttons[1]);
            if (a != i && b != i) continue;
            const auto other = a == i ? b : a;
            if (other < 6 && (st_[other] == St::Idle || st_[other] == St::Pending)) return true;
        }
        return false;
    };
    for (size_t i = 0; i < 6; ++i) {
        if (!in.button[i]) {
            st_[i] = St::Idle;
            continue;
        }
        if (st_[i] == St::Idle) {
            st_[i] = canCombine(i) ? St::Pending : St::Solo;
            age_[i] = 0;
        } else {
            ++age_[i];
        }
    }
    // A combination whose partner was let go is spent.
    for (size_t i = 0; i < 6; ++i)
        if (st_[i] == St::Combo) {
            const auto& c = p_.combos[static_cast<size_t>(combo_[i])];
            const auto other = static_cast<size_t>(c.buttons[0]) == i ? c.buttons[1] : c.buttons[0];
            if (!in.button[static_cast<size_t>(other)]) st_[i] = St::Spent;
        }
    // New combinations: both buttons still waiting.
    for (size_t k = 0; k < p_.combos.size(); ++k) {
        const auto a = static_cast<size_t>(p_.combos[k].buttons[0]), b = static_cast<size_t>(p_.combos[k].buttons[1]);
        if (a >= 6 || b >= 6) continue;
        if (st_[a] == St::Pending && st_[b] == St::Pending) {
            st_[a] = st_[b] = St::Combo;
            combo_[a] = combo_[b] = static_cast<int>(k);
        }
    }
    // Waited long enough: the button is on its own.
    for (size_t i = 0; i < 6; ++i)
        if (st_[i] == St::Pending && age_[i] >= p_.comboWindow) st_[i] = St::Solo;
    PadState out;
    for (size_t i = 0; i < 6; ++i) {
        if (st_[i] == St::Solo) out.held[static_cast<size_t>(p_.button[i])] = true;
        if (st_[i] == St::Combo) out.held[static_cast<size_t>(p_.combos[static_cast<size_t>(combo_[i])].output)] = true;
    }
    if (in.start) out.held[static_cast<size_t>(Pad::Start)] = true;
    if (in.coin) out.held[static_cast<size_t>(Pad::Select)] = true;
    out.held[static_cast<size_t>(Pad::None)] = false;
    out.up = in.up && !in.down;
    out.down = in.down && !in.up;
    out.left = in.left && !in.right;
    out.right = in.right && !in.left;
    out.lx = out.left ? 0x00 : out.right ? 0xff : 0x80;
    out.ly = out.up ? 0x00 : out.down ? 0xff : 0x80;
    return out;
}

}  // namespace zen1::emu::ps2

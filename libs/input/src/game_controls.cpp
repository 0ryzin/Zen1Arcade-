// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/input/game_controls.hpp"

#include "zen1/settings.hpp"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace zen1::input {

namespace {
const char* const kDirections[4] = {"up", "down", "left", "right"};

bool validAction(const std::string& a) {
    if (a.size() == 2 && a[0] == 'b' && a[1] >= '1' && a[1] <= '6') return true;
    return std::find(std::begin(kDirections), std::end(kDirections), a) != std::end(kDirections);
}

std::string upper(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}
}  // namespace

std::string slotKey(int slot) { return "b" + std::to_string(slot + 1); }

int slotOf(const std::string& action, const std::vector<std::string>& names) {
    for (size_t i = 0; i < names.size() && i < 6; ++i)
        if (!names[i].empty() && names[i] == action) return static_cast<int>(i);
    return -1;
}

bool GameControls::isDefault() const {
    for (int c = 0; c < 6; ++c)
        if (assign[static_cast<size_t>(c)] != c) return false;
    return keys.empty();
}

std::array<bool, 6> GameControls::apply(const std::array<bool, 6>& cabinet) const {
    std::array<bool, 6> out{};
    for (size_t c = 0; c < 6; ++c) {
        const int s = assign[c];
        if (s >= 0 && s < 6 && cabinet[c]) out[static_cast<size_t>(s)] = true;
    }
    return out;
}

std::vector<std::string> GameControls::actions(const std::vector<std::string>& names) {
    std::vector<std::string> out;
    for (size_t i = 0; i < names.size() && i < 6; ++i)
        if (!names[i].empty() && std::find(out.begin(), out.end(), names[i]) == out.end()) out.push_back(names[i]);
    return out;
}

std::vector<int> GameControls::buttonsFor(const std::string& action, const std::vector<std::string>& names) const {
    std::vector<int> out;
    for (int c = 0; c < 6; ++c) {
        const int s = assign[static_cast<size_t>(c)];
        if (s >= 0 && static_cast<size_t>(s) < names.size() && names[static_cast<size_t>(s)] == action) out.push_back(c);
    }
    return out;
}

std::string GameControls::bindButton(const std::string& action, int c, const std::vector<std::string>& names) {
    const int slot = slotOf(action, names);
    if (slot < 0 || c < 0 || c > 5) return {};
    const int oldSlot = assign[static_cast<size_t>(c)];
    const std::string old = oldSlot >= 0 && static_cast<size_t>(oldSlot) < names.size() ? names[static_cast<size_t>(oldSlot)] : "";
    if (old == action) return {};
    const auto mine = buttonsFor(action, names);  // before the change
    assign[static_cast<size_t>(c)] = slot;
    if (old.empty() || !buttonsFor(old, names).empty()) return {};
    // The other action has no button left: it takes this action's previous ones.
    const int otherSlot = slotOf(old, names);
    for (int b : mine) assign[static_cast<size_t>(b)] = otherSlot;
    return old;
}

std::string GameControls::bindKey(const std::string& action, const std::string& key) {
    if (!validAction(action) || key.empty()) return {};
    std::string moved;
    for (auto it = keys.begin(); it != keys.end();) {
        if (it->first != action && upper(it->second) == upper(key)) {
            moved = it->first;
            it = keys.erase(it);
        } else {
            ++it;
        }
    }
    keys[action] = key;
    return moved;
}

bool reservedKey(const std::string& name) {
    static const char* const kReserved[] = {"ESCAPE", "F5", "F9", "RETURN", "ENTER", "1", "2"};
    const std::string u = upper(name);
    for (const char* r : kReserved)
        if (u == r) return true;
    return false;
}

GameControls loadGameControls(const std::filesystem::path& file) {
    GameControls c;
    Settings s;
    if (file.empty() || !s.load(file)) return c;
    for (int b = 0; b < 6; ++b) {
        const std::string k = "controls.button" + std::to_string(b + 1);
        if (!s.has(k)) continue;
        const long long v = s.getInt(k, b + 1);
        if (v >= 0 && v <= 6) c.assign[static_cast<size_t>(b)] = static_cast<int>(v) - 1;
    }
    for (const auto& k : s.keysIn("controls")) {
        if (k.rfind("key_", 0) != 0) continue;
        const std::string action = k.substr(4);
        const std::string key = s.getString("controls." + k);
        if (validAction(action) && !key.empty() && !reservedKey(key)) c.keys[action] = key;
    }
    return c;
}

bool saveGameControls(const std::filesystem::path& file, const GameControls& c, const std::string& title,
                      std::string* error) {
    if (file.empty()) {
        if (error) *error = "no file for this game";
        return false;
    }
    if (c.isDefault()) return resetGameControls(file, error);
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    Settings s;
    if (!title.empty()) s.set("controls.title", title);
    for (int b = 0; b < 6; ++b) s.set("controls.button" + std::to_string(b + 1), static_cast<long long>(c.assign[static_cast<size_t>(b)] + 1));
    for (const auto& [action, key] : c.keys) s.set("controls.key_" + action, key);
    return s.save(file, error);
}

bool resetGameControls(const std::filesystem::path& file, std::string* error) {
    std::error_code ec;
    std::filesystem::remove(file, ec);
    if (ec && error) *error = ec.message();
    return !ec;
}

std::filesystem::path gameControlsFile(const std::filesystem::path& configsDir, const std::string& key) {
    if (key.empty() || key.size() > 120) return {};
    for (unsigned char ch : key)
        if (!(std::isalnum(ch) || ch == '-' || ch == '_' || ch == '.')) return {};
    if (key.find("..") != std::string::npos) return {};
    return configsDir / "controls" / (key + ".toml");
}

}  // namespace zen1::input

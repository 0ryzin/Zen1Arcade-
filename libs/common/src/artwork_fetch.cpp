// SPDX-License-Identifier: GPL-3.0-or-later
#include "zen1/artwork_fetch.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace zen1::artwork {

namespace {
struct Name { Outcome o; const char* name; const char* text; };
constexpr Name kNames[] = {
    {Outcome::Saved, "saved", "Artwork downloaded"},
    {Outcome::NotFound, "not_found", "No matching artwork found"},
    {Outcome::ProviderDown, "provider_down", "Artwork provider unavailable"},
    {Outcome::RateLimited, "rate_limited", "Artwork provider asked us to slow down"},
    {Outcome::Network, "network", "Network connection failure"},
    {Outcome::Tls, "tls", "Secure connection failed"},
    {Outcome::Timeout, "timeout", "Artwork provider did not answer in time"},
    {Outcome::BadImage, "bad_image", "Invalid or corrupted image received"},
    {Outcome::Storage, "storage", "Could not save artwork (permission or storage)"},
};
std::uint32_t be32(const unsigned char* p) { return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) | p[3]; }
}  // namespace

const char* outcomeName(Outcome o) {
    for (const auto& n : kNames)
        if (n.o == o) return n.name;
    return "?";
}
std::optional<Outcome> outcomeFromName(std::string_view s) {
    for (const auto& n : kNames)
        if (s == n.name) return n.o;
    return std::nullopt;
}
std::string outcomeText(Outcome o) {
    for (const auto& n : kNames)
        if (n.o == o) return n.text;
    return "?";
}
bool isTransient(Outcome o) {
    switch (o) {
    case Outcome::ProviderDown: case Outcome::RateLimited: case Outcome::Network: case Outcome::Tls:
    case Outcome::Timeout: case Outcome::Storage: return true;
    default: return false;
    }
}

Outcome classifyHttp(int status) {
    if (status >= 200 && status < 300) return Outcome::Saved;
    if (status == 404 || status == 410) return Outcome::NotFound;
    if (status == 429) return Outcome::RateLimited;
    if (status == 408 || status == 504) return Outcome::Timeout;
    return Outcome::ProviderDown;  // 401/403 (refused), 5xx, anything unexpected
}

ImageKind sniffImage(std::string_view d, int* width, int* height) {
    const auto* p = reinterpret_cast<const unsigned char*>(d.data());
    const size_t n = d.size();
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    if (n >= 8 && std::equal(sig, sig + 8, p)) {
        if (n < 8 + 25 + 12 + 12) return ImageKind::None;
        if (be32(p + 8) != 13 || std::string_view(d.substr(12, 4)) != "IHDR") return ImageKind::None;
        const std::uint32_t w = be32(p + 16), h = be32(p + 20);
        if (w == 0 || h == 0 || w > 30000 || h > 30000) return ImageKind::None;
        size_t pos = 8;
        bool idat = false;
        while (pos + 12 <= n) {
            const std::uint32_t len = be32(p + pos);
            if (len > 0x7fffffffu || pos + 12 + size_t(len) > n) return ImageKind::None;  // cut short
            const std::string_view type = d.substr(pos + 4, 4);
            if (type == "IDAT") idat = true;
            if (type == "IEND") {
                if (!idat) return ImageKind::None;
                if (width) *width = int(w);
                if (height) *height = int(h);
                return ImageKind::Png;
            }
            pos += 12 + len;
        }
        return ImageKind::None;
    }
    if (n >= 4 && p[0] == 0xff && p[1] == 0xd8 && p[2] == 0xff) {
        size_t e = n;
        while (e > 2 && p[e - 1] == 0) --e;  // some encoders pad
        return (e >= 4 && p[e - 2] == 0xff && p[e - 1] == 0xd9) ? ImageKind::Jpeg : ImageKind::None;
    }
    if (n >= 16 && d.substr(0, 4) == "RIFF" && d.substr(8, 4) == "WEBP") {
        const std::uint32_t sz = p[4] | (p[5] << 8) | (p[6] << 16) | (std::uint32_t(p[7]) << 24);
        return (size_t(sz) + 8 <= n && sz >= 12) ? ImageKind::Webp : ImageKind::None;
    }
    return ImageKind::None;
}

bool looksCompleteFromEnds(std::string_view head, std::string_view tail, std::uint64_t fileSize) {
    if (fileSize < 16 || head.size() < 8) return false;
    const auto* h = reinterpret_cast<const unsigned char*>(head.data());
    static const unsigned char sig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    if (std::equal(sig, sig + 8, h)) return tail.size() >= 12 && tail.substr(tail.size() - 8, 4) == "IEND";
    if (h[0] == 0xff && h[1] == 0xd8) {
        size_t e = tail.size();
        while (e > 2 && tail[e - 1] == 0) --e;
        return e >= 2 && static_cast<unsigned char>(tail[e - 2]) == 0xff && static_cast<unsigned char>(tail[e - 1]) == 0xd9;
    }
    if (head.substr(0, 4) == "RIFF" && head.substr(8, 4) == "WEBP") {
        const std::uint32_t sz = h[4] | (h[5] << 8) | (h[6] << 16) | (std::uint32_t(h[7]) << 24);
        return std::uint64_t(sz) + 8 <= fileSize;
    }
    return false;
}

std::optional<std::string> symlinkTarget(std::string_view body) {
    while (!body.empty() && (body.back() == '\n' || body.back() == '\r' || body.back() == ' ')) body.remove_suffix(1);
    if (body.size() < 5 || body.size() > 300) return std::nullopt;
    for (unsigned char c : body)
        if (c < 0x20 || c == 0x7f) return std::nullopt;
    std::string s(body);
    std::string low = s;
    for (auto& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
    if (low.compare(low.size() - 4, 4, ".png") != 0) return std::nullopt;
    if (s[0] == '/' || s.find("://") != std::string::npos || s.find('\\') != std::string::npos) return std::nullopt;
    if (s.find("<") != std::string::npos || s.find('>') != std::string::npos) return std::nullopt;
    // "../Named_Titles/x.png" is fine (a sibling folder); anything that climbs further is not.
    size_t ups = 0, at = 0;
    while (s.compare(at, 3, "../") == 0) { ++ups; at += 3; }
    if (ups > 1 || s.find("..", at) != std::string::npos) return std::nullopt;
    return s;
}

std::vector<std::string> nameVariants(const std::string& name) {
    std::vector<std::string> out;
    auto add = [&](const std::string& s) {
        if (!s.empty() && s != name && std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
    };
    // Revision / version / state tags at the end: "(Rev 1)", "(Rev A)", "(v1.1)", "(Beta)", "(Proto)", "(Unl)", "(Sample)".
    std::string base = name;
    for (;;) {
        const size_t open = base.rfind(" (");
        if (open == std::string::npos || base.empty() || base.back() != ')') break;
        const std::string tag = base.substr(open + 2, base.size() - open - 3);
        const bool rev = tag.rfind("Rev ", 0) == 0 || tag.rfind("v", 0) == 0 || tag == "Beta" || tag == "Proto" ||
                         tag == "Unl" || tag == "Sample" || tag == "Demo" || tag == "Alt" || tag.rfind("Beta ", 0) == 0 ||
                         tag.rfind("Proto ", 0) == 0;
        if (!rev) break;
        base.erase(open);
    }
    // The regions are the first parenthesised group: "Name (USA)" / "Name (Japan, USA)".
    const size_t open = base.find(" (");
    if (open != std::string::npos) {
        const size_t close = base.find(')', open);
        if (close != std::string::npos) {
            const std::string title = base.substr(0, open), rest = base.substr(close + 1);
            const std::string region = base.substr(open + 2, close - open - 2);
            static const char* const alts[] = {"USA", "USA, Europe", "World", "Europe", "Japan, USA", "Japan"};
            for (const char* a : alts)
                if (region != a) add(title + " (" + a + ")" + rest);
        }
    }
    if (base != name) out.insert(out.begin(), base);  // the same region, no revision tag, tried first
    return out;
}

// ---- ledger ---------------------------------------------------------------------------------------------------
std::int64_t retryDelay(Outcome o, int attempts) {
    attempts = std::max(1, std::min(attempts, 8));
    const std::int64_t minute = 60, hour = 3600, day = 86400;
    switch (o) {
    case Outcome::NotFound: return attempts == 1 ? 7 * day : attempts == 2 ? 14 * day : 30 * day;
    case Outcome::BadImage: return std::min<std::int64_t>(2 * day, hour << (2 * (attempts - 1)));
    case Outcome::Storage: return 10 * minute;
    case Outcome::Saved: return 0;
    default: {  // transient: 5 min, 15 min, 45 min ... at most 6 hours
        std::int64_t d = 5 * minute;
        for (int i = 1; i < attempts; ++i) d *= 3;
        return std::min<std::int64_t>(d, 6 * hour);
    }
    }
}

static std::string clean(std::string s) {
    for (auto& c : s)
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    if (s.size() > 160) s.resize(160);
    return s;
}

void Ledger::record(const std::string& key, const std::string& kind, Outcome o, const std::string& provider,
                    const std::string& detail, std::int64_t now) {
    if (o == Outcome::Saved) {
        clear(key, kind);
        return;
    }
    auto& e = entries_[{key, kind}];
    e.attempts = (e.when != 0 && e.outcome == o) ? std::min(e.attempts + 1, 8) : 1;
    e.outcome = o;
    e.when = now;
    e.provider = clean(provider);
    e.detail = clean(detail);
}
void Ledger::clear(const std::string& key, const std::string& kind) { entries_.erase({key, kind}); }
const LedgerEntry* Ledger::find(const std::string& key, const std::string& kind) const {
    auto it = entries_.find({key, kind});
    return it == entries_.end() ? nullptr : &it->second;
}
bool Ledger::due(const std::string& key, const std::string& kind, std::int64_t now, bool force) const {
    const auto* e = find(key, kind);
    if (!e) return true;
    if (force) return now - e->when >= 20;
    return now - e->when >= retryDelay(e->outcome, e->attempts);
}
std::map<std::string, size_t> Ledger::countByOutcome() const {
    std::map<std::string, size_t> m;
    for (const auto& [k, e] : entries_) ++m[outcomeName(e.outcome)];
    return m;
}

std::string Ledger::serialize() const {
    std::ostringstream o;
    o << "# Zen1 artwork ledger: key, kind, unix time, outcome, tries, provider, detail. Safe to delete.\n";
    for (const auto& [k, e] : entries_)
        o << k.first << '\t' << k.second << '\t' << e.when << '\t' << outcomeName(e.outcome) << '\t' << e.attempts << '\t'
          << e.provider << '\t' << e.detail << '\n';
    return o.str();
}

Ledger Ledger::parse(const std::string& text) {
    Ledger l;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> f;
        size_t s = 0;
        for (;;) {
            const size_t t = line.find('\t', s);
            if (t == std::string::npos) { f.push_back(line.substr(s)); break; }
            f.push_back(line.substr(s, t - s));
            s = t + 1;
        }
        if (f.size() < 5) continue;
        const auto o = outcomeFromName(f[3]);
        if (!o || *o == Outcome::Saved) continue;
        LedgerEntry e;
        try { e.when = std::stoll(f[2]); e.attempts = std::stoi(f[4]); } catch (...) { continue; }
        e.outcome = *o;
        if (f.size() > 5) e.provider = f[5];
        if (f.size() > 6) e.detail = f[6];
        l.entries_[{f[0], f[1]}] = e;
    }
    return l;
}

bool Ledger::load(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    *this = parse(ss.str());
    return true;
}
bool Ledger::save(const std::string& path) const {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f << serialize();
        if (!f) return false;
    }
    fs::rename(tmp, path, ec);
    return !ec;
}

}  // namespace zen1::artwork

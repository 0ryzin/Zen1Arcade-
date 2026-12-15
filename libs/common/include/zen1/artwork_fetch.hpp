// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Qt-free parts of the artwork downloader, so they can be tested on their own:
//   - what a server's answer means (found / not there / provider down / network / TLS ...),
//   - whether bytes are really an image (a half-sent file or an error page is not),
//   - libretro-thumbnails "symlink" answers (a short text naming the real file),
//   - alternative names for one game (other regions / revisions),
//   - the ledger: what was looked for, what came of it and when to look again.
// The network side is apps/frontend/artwork_fetcher.cpp.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace zen1::artwork {

// What became of one look for one picture.
enum class Outcome {
    Saved,
    NotFound,      // the provider answered: it has no such picture
    ProviderDown,  // the provider answered with an error (5xx, 403 ...) or nonsense
    RateLimited,   // 429: asked too often
    Network,       // no connection / DNS / refused / reset
    Tls,           // the secure connection could not be set up
    Timeout,       // no (complete) answer in time
    BadImage,      // an answer, but not a usable image
    Storage        // could not write the file
};

const char* outcomeName(Outcome o);                       // "not_found", "tls" ... (the ledger's words)
std::optional<Outcome> outcomeFromName(std::string_view s);
// For the Setup screen: short, plain words.
std::string outcomeText(Outcome o);
// Failures that say nothing about the picture: try again later (not "not found").
bool isTransient(Outcome o);

// HTTP status -> outcome (200..299 -> Saved means "got a body to check").
Outcome classifyHttp(int status);

enum class ImageKind { None, Png, Jpeg, Webp };
// Is this complete, well-formed image data? PNG: signature, IHDR, chunk chain, IDAT, IEND; JPEG: SOI ... EOI;
// WebP: RIFF size matches. Does not decode pixels (the picture loader does that and reports a bad file).
ImageKind sniffImage(std::string_view data, int* width = nullptr, int* height = nullptr);
// The same from the first and last bytes of a file of `fileSize` bytes (cheap start-up check): catches empty and
// truncated files without reading them all.
bool looksCompleteFromEnds(std::string_view head, std::string_view tail, std::uint64_t fileSize);

// libretro-thumbnails keeps duplicates as git symlinks; the raw file server answers with the target path as text
// ("Super Mario World (Europe).png"). The target (relative, no "..", no scheme) or nullopt.
std::optional<std::string> symlinkTarget(std::string_view body);

// Other names to try for the same game when the exact one has no picture: the same title in another region
// ("(USA)" -> "(USA, Europe)", "(World)", "(Europe)") and without a revision tag. The exact name is not included.
std::vector<std::string> nameVariants(const std::string& name);

// ---- ledger -------------------------------------------------------------------------------------------------
struct LedgerEntry {
    std::int64_t when = 0;  // unix seconds of the last try
    Outcome outcome = Outcome::NotFound;
    int attempts = 1;
    std::string provider;
    std::string detail;
};

// Seconds to wait before looking again after `attempts` tries ending in `o`.
std::int64_t retryDelay(Outcome o, int attempts);

class Ledger {
public:
    // key + kind -> entry. A picture that was saved has no entry.
    void record(const std::string& key, const std::string& kind, Outcome o, const std::string& provider,
                const std::string& detail, std::int64_t now);
    void clear(const std::string& key, const std::string& kind);
    const LedgerEntry* find(const std::string& key, const std::string& kind) const;
    // True when it should be looked for now: no entry, or its time has come, or `force` for everything that is not
    // simply too recent to be worth it (a try in the last 20 seconds).
    bool due(const std::string& key, const std::string& kind, std::int64_t now, bool force) const;
    // Forget every entry (the user asked to look again).
    void clearAll() { entries_.clear(); }
    size_t size() const { return entries_.size(); }
    std::map<std::string, size_t> countByOutcome() const;

    std::string serialize() const;
    static Ledger parse(const std::string& text);
    bool load(const std::string& path);
    bool save(const std::string& path) const;  // atomic: written beside, then renamed

private:
    std::map<std::pair<std::string, std::string>, LedgerEntry> entries_;
};

}  // namespace zen1::artwork

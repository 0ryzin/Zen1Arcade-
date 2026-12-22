// SPDX-License-Identifier: GPL-3.0-or-later
// The artwork downloader's decisions: what an answer means, whether bytes are an image, libretro symlink answers,
// name variants and the ledger (what to look for again, and when). The network side is tested by
// zen1_artwork_fetch_test on the build server (local mock servers, then the real providers).
#include "zen1/artwork_fetch.hpp"
#include "zen1_test.hpp"

#include <filesystem>
#include <fstream>
#include <string>

using namespace zen1::artwork;

namespace {
void be32(std::string& s, std::uint32_t v) {
    for (int i = 3; i >= 0; --i) s.push_back(char((v >> (8 * i)) & 0xff));
}
void chunk(std::string& s, const char* type, const std::string& data) {
    be32(s, std::uint32_t(data.size()));
    s += type;
    s += data;
    be32(s, 0);  // CRC is not checked here (the picture loader does)
}
std::string png(std::uint32_t w = 4, std::uint32_t h = 3, bool iend = true, bool idat = true) {
    std::string s = "\x89PNG\r\n\x1a\n";
    std::string ihdr;
    be32(ihdr, w);
    be32(ihdr, h);
    ihdr += std::string("\x08\x06\x00\x00\x00", 5);
    chunk(s, "IHDR", ihdr);
    if (idat) chunk(s, "IDAT", std::string(20, 'x'));
    if (iend) chunk(s, "IEND", "");
    return s;
}
}  // namespace

TEST("Artwork: a server's answer is told apart, not all called 'offline'") {
    CHECK(classifyHttp(200) == Outcome::Saved);
    CHECK(classifyHttp(404) == Outcome::NotFound);
    CHECK(classifyHttp(410) == Outcome::NotFound);
    CHECK(classifyHttp(429) == Outcome::RateLimited);
    CHECK(classifyHttp(403) == Outcome::ProviderDown);
    CHECK(classifyHttp(500) == Outcome::ProviderDown);
    CHECK(classifyHttp(503) == Outcome::ProviderDown);
    CHECK(classifyHttp(504) == Outcome::Timeout);
    CHECK(isTransient(Outcome::Network) && isTransient(Outcome::Tls) && isTransient(Outcome::ProviderDown));
    CHECK(!isTransient(Outcome::NotFound) && !isTransient(Outcome::BadImage));
    for (Outcome o : {Outcome::NotFound, Outcome::ProviderDown, Outcome::RateLimited, Outcome::Network, Outcome::Tls,
                      Outcome::Timeout, Outcome::BadImage, Outcome::Storage}) {
        CHECK(outcomeFromName(outcomeName(o)) == o);
        CHECK(!outcomeText(o).empty() && outcomeText(o).find("offline") == std::string::npos);
    }
}

TEST("Artwork: only complete images are accepted (not error pages, not half files)") {
    int w = 0, h = 0;
    CHECK(sniffImage(png(4, 3), &w, &h) == ImageKind::Png && w == 4 && h == 3);
    CHECK(sniffImage(png(4, 3, false)) == ImageKind::None);          // cut before IEND
    CHECK(sniffImage(png(4, 3, true, false)) == ImageKind::None);    // no image data
    CHECK(sniffImage(png(0, 3)) == ImageKind::None);
    const std::string full = png();
    CHECK(sniffImage(full.substr(0, full.size() - 20)) == ImageKind::None);
    CHECK(sniffImage("<html><body>403 Forbidden</body></html>") == ImageKind::None);
    CHECK(sniffImage("") == ImageKind::None);
    CHECK(sniffImage("Super Mario World (Europe).png") == ImageKind::None);
    const std::string jpg = std::string("\xff\xd8\xff\xe0", 4) + std::string(40, 'j') + std::string("\xff\xd9", 2);
    CHECK(sniffImage(jpg) == ImageKind::Jpeg);
    CHECK(sniffImage(jpg.substr(0, 30)) == ImageKind::None);
    std::string webp = "RIFF";
    be32(webp, 0);
    webp[4] = 30; webp[5] = webp[6] = webp[7] = 0;  // little-endian size: 30 -> 38 bytes
    webp += "WEBPVP8 " + std::string(22, 'w');
    CHECK(sniffImage(webp) == ImageKind::Webp);
    // The cheap check from the two ends of a file
    CHECK(looksCompleteFromEnds(full.substr(0, 64), full.substr(full.size() - 16), full.size()));
    CHECK(!looksCompleteFromEnds(full.substr(0, 40), full.substr(full.size() - 16, 10), full.size() + 500));
    CHECK(!looksCompleteFromEnds("", "", 0));
}

TEST("Artwork: libretro-thumbnails symlink answers name the real file") {
    CHECK(symlinkTarget("Super Mario World (Europe).png") == std::optional<std::string>("Super Mario World (Europe).png"));
    CHECK(symlinkTarget("Super Mario World (Europe).png\n") == std::optional<std::string>("Super Mario World (Europe).png"));
    CHECK(symlinkTarget("../Named_Titles/Sonic.png") == std::optional<std::string>("../Named_Titles/Sonic.png"));
    CHECK(!symlinkTarget("../../etc/passwd.png"));
    CHECK(!symlinkTarget("/etc/passwd.png"));
    CHECK(!symlinkTarget("https://evil.example/x.png"));
    CHECK(!symlinkTarget("<html>Not Found.png</html>"));
    CHECK(!symlinkTarget("Not Found"));
    CHECK(!symlinkTarget(""));
    CHECK(!symlinkTarget(std::string(400, 'a') + ".png"));
    CHECK(!symlinkTarget("a\x01.png"));
}

TEST("Artwork: other regions and revisions of the same game") {
    auto has = [](const std::vector<std::string>& v, const std::string& s) { return std::find(v.begin(), v.end(), s) != v.end(); };
    const auto a = nameVariants("Super Mario World (USA)");
    CHECK(has(a, "Super Mario World (USA, Europe)") && has(a, "Super Mario World (Europe)") && has(a, "Super Mario World (World)"));
    CHECK(!has(a, "Super Mario World (USA)"));
    const auto b = nameVariants("Metroid (USA) (Rev 1)");
    CHECK(!b.empty() && b[0] == "Metroid (USA)");  // the same region without the revision comes first
    CHECK(has(b, "Metroid (Europe)"));
    CHECK(nameVariants("Galaga").empty());
    CHECK(has(nameVariants("Zelda (Europe) (Beta)"), "Zelda (Europe)"));
}

TEST("Artwork: the ledger remembers what failed and why, and when to look again") {
    Ledger l;
    const std::int64_t t0 = 1'000'000;
    CHECK(l.due("snes-1", "logos", t0, false));  // nothing recorded: look
    l.record("snes-1", "logos", Outcome::NotFound, "libretro", "HTTP 404", t0);
    CHECK(!l.due("snes-1", "logos", t0 + 3600, false));          // not found: not again within a week
    CHECK(l.due("snes-1", "logos", t0 + 8 * 86400, false));
    CHECK(l.due("snes-1", "logos", t0 + 30, true));              // "download now": yes, even a not-found
    CHECK(!l.due("snes-1", "logos", t0 + 5, true));              // but not twice in 20 s
    l.record("a", "flyers", Outcome::Network, "arcadeitalia", "connection refused", t0);
    CHECK(!l.due("a", "flyers", t0 + 60, false));
    CHECK(l.due("a", "flyers", t0 + 6 * 60, false));             // a network failure: soon again
    l.record("a", "flyers", Outcome::Network, "arcadeitalia", "connection refused", t0 + 400);
    CHECK(l.find("a", "flyers")->attempts == 2);
    CHECK(retryDelay(Outcome::Network, 2) > retryDelay(Outcome::Network, 1));  // backs off
    CHECK(retryDelay(Outcome::Network, 8) <= 6 * 3600);
    l.record("a", "flyers", Outcome::Saved, "", "", t0 + 500);    // found at last: no entry left
    CHECK(l.find("a", "flyers") == nullptr);
    // Round trip through a file, including odd characters
    l.record("ps2-SLES-123", "titles", Outcome::Tls, "mirror\twith tab", "handshake\nfailed", t0);
    const auto dir = std::filesystem::temp_directory_path() / "zen1-ledger-test";
    std::filesystem::create_directories(dir);
    const std::string file = (dir / "ledger.tsv").string();
    CHECK(l.save(file));
    Ledger m;
    CHECK(m.load(file));
    CHECK(m.size() == l.size());
    const auto* e = m.find("ps2-SLES-123", "titles");
    CHECK(e && e->outcome == Outcome::Tls && e->provider == "mirror with tab" && e->detail == "handshake failed");
    CHECK(m.countByOutcome()["not_found"] == 1);
    // A damaged line is skipped, the others survive
    std::ofstream(file, std::ios::app) << "garbage\nx\ty\tz\n";
    Ledger n;
    CHECK(n.load(file) && n.size() == l.size());
    std::filesystem::remove_all(dir);
}

#include "zen1/arcade_art.hpp"
#include "zen1/emu/games.hpp"

TEST("Artwork: every arcade game has its exact picture file, Pac-Man's logo included") {
    CHECK_EQ(zen1::artwork::arcadeArtFile("pacman", "logos"), std::string("Pac-Man (Coleco, rev. 29)"));
    CHECK_EQ(zen1::artwork::arcadeArtFile("pacman", "flyers"), std::string("Pac-Man (Midway)"));
    CHECK_EQ(zen1::artwork::arcadeArtFile("frogger", "logos"), std::string("Frogger"));
    CHECK(zen1::artwork::arcadeArtFile("pacman", "nonsense").empty());
    CHECK(zen1::artwork::arcadeArtFile("no-such-game", "logos").empty());
    CHECK(zen1::artwork::arcadeArtVersion().size() == 16);
    int without = 0, games = 0;
    for (const auto& g : zen1::emu::supportedGames()) {
        if (!g.parent.empty()) continue;
        ++games;
        without += zen1::artwork::arcadeArtFile(g.set, "logos").empty();
    }
    CHECK(games > 50 && without <= 1);
}

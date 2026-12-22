// SPDX-License-Identifier: GPL-3.0-or-later
//
// The artwork downloader without a window, against
//   --mock http://127.0.0.1:PORT [--tls https://127.0.0.1:PORT2]   tools/art_mock_server.py (answers well and badly)
//   --real                                                           the real providers (needs the internet)
// Exit code 0 when every check held.
#include "artwork_fetcher.hpp"

#include "zen1/artwork_fetch.hpp"
#include "zen1/log.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QMap>
#include <QNetworkRequest>
#include <QSslSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

namespace art = zen1::artwork;
static int g_fail = 0;
#define CHECK(c, what)                                                                  \
    do {                                                                                \
        if (c) std::printf("PASS  %s\n", what);                                         \
        else { std::printf("FAIL  %s   (%s)\n", what, #c); ++g_fail; }                  \
    } while (0)

static ArtReport runJobs(QNetworkAccessManager& net, art::Ledger& ledger, const QList<ArtJob>& jobs, const ArtSources& src,
                         int timeoutMs = 3000, QStringList* statuses = nullptr) {
    ArtworkFetcher f(&net, &ledger);
    f.setTimeoutMs(timeoutMs);
    f.setGapMs(5);
    ArtReport out;
    QEventLoop loop;
    QObject::connect(&f, &ArtworkFetcher::finished, &loop, [&](const ArtReport& r) { out = r; loop.quit(); });
    if (statuses) QObject::connect(&f, &ArtworkFetcher::status, &loop, [statuses](const QString& s) { statuses->append(s); });
    QTimer::singleShot(120000, &loop, &QEventLoop::quit);
    f.run(jobs, src);
    loop.exec();
    return out;
}

static ArtJob arcadeJob(const QString& dir, const QString& set, const QString& kind = QStringLiteral("flyers"), const QString& title = {}) {
    ArtJob j;
    j.key = j.set = set;
    j.kind = kind;
    j.title = title.isEmpty() ? set : title;
    j.arcade = true;
    j.system = QStringLiteral("MAME");
    j.savePath = dir + QStringLiteral("/downloaded/") + kind + QLatin1Char('/') + set + QStringLiteral(".png");
    return j;
}
static ArtJob consoleJob(const QString& dir, const QString& key, const QString& name, const QString& kind = QStringLiteral("logos"),
                         const QString& system = QStringLiteral("Nintendo_-_Super_Nintendo_Entertainment_System")) {
    ArtJob j;
    j.key = j.set = key;
    j.kind = kind;
    j.title = name;
    j.name = name;
    j.system = system;
    j.savePath = dir + QStringLiteral("/downloaded/") + kind + QLatin1Char('/') + key + QStringLiteral(".png");
    return j;
}
static bool validFile(const QString& p) {
    QFile f(p);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray d = f.readAll();
    return art::sniffImage(std::string_view(d.constData(), static_cast<size_t>(d.size()))) != art::ImageKind::None && !QImage(p).isNull();
}
static int mockCount(QNetworkAccessManager& net, const QString& base, const QString& what) {
    QNetworkReply* r = net.get(QNetworkRequest(QUrl(base + QStringLiteral("/count"))));
    QEventLoop loop;
    QObject::connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    const QByteArray b = r->readAll();
    r->deleteLater();
    const QByteArray needle = "\"" + what.toUtf8() + "\": ";
    const int at = b.indexOf(needle);
    int n = 0;  // (QByteArray::toInt() fails when anything follows the digits)
    for (int i = at + needle.size(); at >= 0 && i < b.size() && b[i] >= '0' && b[i] <= '9'; ++i) n = n * 10 + (b[i] - '0');
    return n;
}

static void mockTests(const QString& base, const QString& tls) {
    QTemporaryDir tmp;
    const QString dir = tmp.path();
    QNetworkAccessManager net;
    auto src = [&](const QString& arcadeDir, const QString& consoleDir, const QString& mirrorDir = {}) {
        ArtSources s;
        s.arcade = base + QStringLiteral("/") + arcadeDir + QStringLiteral("/{kind}/{set}.png");
        s.console = consoleDir.isEmpty() ? QString() : base + QStringLiteral("/") + consoleDir + QStringLiteral("/{kind}/{name}.png");
        s.consoleMirror = mirrorDir.isEmpty() ? QString() : base + QStringLiteral("/") + mirrorDir + QStringLiteral("/{kind}/{name}.png");
        s.dat = base + QStringLiteral("/dat/{system}.dat");
        return s;
    };
    std::printf("-- local mock provider %s (TLS support: %s, %s)\n", qPrintable(base), QSslSocket::supportsSsl() ? "yes" : "NO",
                qPrintable(QSslSocket::sslLibraryVersionString()));

    {  // found
        art::Ledger l;
        auto r = runJobs(net, l, {arcadeJob(dir, "a1")}, src("ok", ""));
        CHECK(r.saved == 1 && !r.anyProblem(), "a picture is downloaded");
        CHECK(validFile(dir + "/downloaded/flyers/a1.png"), "the saved file is a valid, decodable image");
        CHECK(l.find("a1", "flyers") == nullptr, "nothing is recorded as missing for it");
    }
    {  // redirect
        art::Ledger l;
        auto r = runJobs(net, l, {arcadeJob(dir, "a2")}, src("redirect", ""));
        CHECK(r.saved == 1 && validFile(dir + "/downloaded/flyers/a2.png"), "a redirect is followed");
    }
    {  // symlink answers
        art::Ledger l;
        auto r = runJobs(net, l, {consoleJob(dir, "snes-1", "Super Mario World (USA)")}, src("missing", "link"));
        CHECK(r.saved == 1 && validFile(dir + "/downloaded/logos/snes-1.png"), "libretro symlink text (\"Real ...png\") is followed to the real picture");
    }
    {  // not found
        art::Ledger l;
        auto r = runJobs(net, l, {arcadeJob(dir, "a3")}, src("missing", ""));
        CHECK(r.saved == 0 && r.notFound == 1 && !r.anyProblem(), "a provider with no such picture is 'not found', not an error");
        const auto* e = l.find("a3", "flyers");
        CHECK(e && e->outcome == art::Outcome::NotFound, "...and it is remembered, with a long wait before looking again");
        CHECK(!QFileInfo::exists(dir + "/downloaded/flyers/a3.png"), "...without leaving an empty marker file");
    }
    {  // fallback chain
        art::Ledger l;
        ArtSources s = src("e500", "missing", "ok");
        auto r = runJobs(net, l, {consoleJob(dir, "snes-2", "Metroid (USA)")}, s);
        CHECK(r.saved == 1 && validFile(dir + "/downloaded/logos/snes-2.png"), "the mirror supplies the picture when the first provider has none");
        auto r2 = runJobs(net, l, {arcadeJob(dir, "a4")}, src("e500", ""));
        CHECK(r2.saved == 0 && r2.providerDown == 1, "a provider returning HTTP 500 is 'provider unavailable'");
        CHECK(l.find("a4", "flyers") && l.find("a4", "flyers")->outcome == art::Outcome::ProviderDown, "...recorded with the reason, to be retried soon");
    }
    {  // circuit breaker: one dead provider does not stop the run or get hammered
        art::Ledger l;
        QList<ArtJob> jobs;
        for (int i = 0; i < 8; ++i) jobs << consoleJob(dir, QStringLiteral("snes-b%1").arg(i), QStringLiteral("Game %1 (USA)").arg(i));
        const int before = mockCount(net, base, "e403");
        auto r = runJobs(net, l, jobs, src("missing", "e403", "ok"));
        const int hits = mockCount(net, base, "e403") - before;
        CHECK(r.saved == 8, "all 8 pictures still arrive from the second provider while the first refuses (HTTP 403)");
        CHECK(hits == 3 && r.down.size() == 1, "the refusing provider is given up on after 3 failures, not asked 8 more times");
    }
    {  // rate limit
        art::Ledger l;
        auto r = runJobs(net, l, {arcadeJob(dir, "a5")}, src("limited", ""));
        CHECK(r.rateLimited == 1 && l.find("a5", "flyers")->outcome == art::Outcome::RateLimited, "HTTP 429 is recorded as rate limited");
    }
    {  // not an image
        art::Ledger l;
        auto r = runJobs(net, l, {arcadeJob(dir, "a6")}, src("html", ""));
        CHECK(r.saved == 0 && r.bad == 1 && !QFileInfo::exists(dir + "/downloaded/flyers/a6.png"), "an HTML page with status 200 is not saved as a picture");
        auto r2 = runJobs(net, l, {arcadeJob(dir, "a7")}, src("truncated", ""));
        CHECK(r2.saved == 0 && r2.bad == 1 && !QFileInfo::exists(dir + "/downloaded/flyers/a7.png"), "a half-sent picture is not saved");
    }
    {  // timeout
        art::Ledger l;
        QList<ArtJob> jobs;
        jobs << arcadeJob(dir, "a8") << arcadeJob(dir, "a9");
        auto r = runJobs(net, l, jobs, src("slow", ""), 700);
        CHECK(r.timeout == 2 || r.providerDown + r.timeout == 2, "a provider too slow is a timeout (and the run goes on)");
        CHECK(l.find("a8", "flyers") && l.find("a8", "flyers")->outcome == art::Outcome::Timeout, "...recorded as a timeout");
    }
    {  // no connection at all
        art::Ledger l;
        ArtSources s;
        s.arcade = QStringLiteral("http://127.0.0.1:9/{kind}/{set}.png");  // nothing listens on the discard port
        QList<ArtJob> jobs;
        for (int i = 0; i < 12; ++i) jobs << arcadeJob(dir, QStringLiteral("n%1").arg(i));
        QStringList statuses;
        auto r = runJobs(net, l, jobs, s, 3000, &statuses);
        CHECK(r.saved == 0 && r.network > 0 && r.stoppedEarly > 0, "with no connection the run stops early instead of failing every picture");
        const QString text = ArtworkFetcher::summary(r);
        CHECK(!text.contains(QStringLiteral("offline"), Qt::CaseInsensitive) && text.contains(QStringLiteral("connection")), "...and says so in plain words");
        std::printf("      summary: %s\n", qPrintable(text));
        CHECK(l.find("n0", "flyers") && l.find("n0", "flyers")->outcome == art::Outcome::Network, "...with the real reason recorded for the next try");
        CHECK(l.find("n11", "flyers") == nullptr, "...and pictures it never tried are not marked as failed");
    }
    {  // existing pictures survive a provider outage
        art::Ledger l;
        runJobs(net, l, {arcadeJob(dir, "keep")}, src("ok", ""));
        const qint64 size = QFileInfo(dir + "/downloaded/flyers/keep.png").size();
        ArtSources dead;
        dead.arcade = QStringLiteral("http://127.0.0.1:9/{kind}/{set}.png");
        runJobs(net, l, {arcadeJob(dir, "other")}, dead);
        CHECK(QFileInfo(dir + "/downloaded/flyers/keep.png").size() == size && validFile(dir + "/downloaded/flyers/keep.png"),
              "a picture already saved is untouched while the provider is unreachable");
    }
    if (!tls.isEmpty()) {  // a certificate that cannot be verified
        art::Ledger l;
        ArtSources s;
        s.arcade = tls + QStringLiteral("/ok/{kind}/{set}.png");
        auto r = runJobs(net, l, {arcadeJob(dir, "t1")}, s);
        if (QSslSocket::supportsSsl()) {
            CHECK(r.saved == 0 && r.tls == 1 && l.find("t1", "flyers")->outcome == art::Outcome::Tls, "an untrusted certificate is a TLS failure, not 'offline'");
            std::printf("      detail: %s\n", l.find("t1", "flyers") ? l.find("t1", "flyers")->detail.c_str() : "-");
        } else {
            CHECK(r.saved == 0 && r.anyProblem(), "without TLS support https requests fail with a reason (this build has no OpenSSL)");
        }
    }
}

// One request to see how a server answers (status, size, type), without saving anything.
static void probe(QNetworkAccessManager& net, const QString& url) {
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) Zen1Arcade (+https://github.com/0ryzin/Zen1Arcade-)"));
    req.setRawHeader("Referer", (QUrl(url).scheme() + QStringLiteral("://") + QUrl(url).host() + QStringLiteral("/")).toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(20000);
    QNetworkReply* r = net.head(req);
    QEventLoop loop;
    QObject::connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    std::printf("probe: HTTP %d, %s bytes, %s, %s <- %s\n", r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                r->hasRawHeader("Content-Length") ? r->rawHeader("Content-Length").constData() : "?",
                qPrintable(r->header(QNetworkRequest::ContentTypeHeader).toString()),
                r->error() == QNetworkReply::NoError ? "ok" : qPrintable(r->errorString()), qPrintable(url));
    r->deleteLater();
}

static void realTests() {
    QTemporaryDir tmp;
    const QString dir = tmp.path();
    QNetworkAccessManager net;
    art::Ledger ledger;
    const ArtSources src = defaultArtSources();
    std::printf("-- real providers (TLS support: %s, %s)\n", QSslSocket::supportsSsl() ? "yes" : "NO", qPrintable(QSslSocket::sslLibraryVersionString()));
    QList<ArtJob> jobs;
    const QString snes = QStringLiteral("Nintendo_-_Super_Nintendo_Entertainment_System");
    jobs << consoleJob(dir, "snes-smw", "Super Mario World (USA)", "logos", snes)
         << consoleJob(dir, "snes-smw", "Super Mario World (USA)", "flyers", snes)
         << consoleJob(dir, "snes-smw", "Super Mario World (USA)", "titles", snes)
         << consoleJob(dir, "snes-starfox", "Star Fox (USA)", "logos", snes)
         << consoleJob(dir, "snes-starfox", "Star Fox (USA)", "flyers", snes)
         << consoleJob(dir, "nes-smb", "Super Mario Bros. (World)", "logos", QStringLiteral("Nintendo_-_Nintendo_Entertainment_System"))
         << consoleJob(dir, "nes-smb", "Super Mario Bros. (World)", "flyers", QStringLiteral("Nintendo_-_Nintendo_Entertainment_System"))
         << consoleJob(dir, "nes-metroid", "Metroid (USA)", "logos", QStringLiteral("Nintendo_-_Nintendo_Entertainment_System"))
         << consoleJob(dir, "md-sor2", "Streets of Rage 2 (USA)", "logos", QStringLiteral("Sega_-_Mega_Drive_-_Genesis"));
    const QMap<QString, QString> titles = {{"mslug", "Metal Slug - Super Vehicle-001"},
                                           {"sf2ce", "Street Fighter II': Champion Edition (World 920513)"},
                                           {"pacman", "Pac-Man (Midway)"}, {"galaga", "Galaga (Namco rev. B)"}};
    for (const QString& set : titles.keys())
        for (const char* kind : {"flyers", "logos", "titles"}) jobs << arcadeJob(dir, set, QString::fromLatin1(kind), titles.value(set));
    // By the built-in list only (the title is no help): Pac-Man's logo is filed under another machine's name.
    for (const char* set : {"frogger", "dino", "dkong", "mspacman"})
        jobs << arcadeJob(dir, QString::fromLatin1(set), QStringLiteral("logos"), QStringLiteral("no such title"));
    for (const char* u : {"https://adb.arcadeitalia.net/media/mame.current/marquees/mslug.png", "https://adb.arcadeitalia.net/",
                          "https://raw.githubusercontent.com/libretro/libretro-database/master/dat/FBNeo%20-%20Arcade%20Games.dat",
                          "https://raw.githubusercontent.com/libretro/libretro-database/master/dat/MAME.dat",
                          "https://thumbnails.libretro.com/MAME/Named_Logos/Metal%20Slug%20-%20Super%20Vehicle-001.png",
                          "https://thumbnails.libretro.com/Nintendo%20-%20Super%20Nintendo%20Entertainment%20System/Named_Logos/Super%20Mario%20World%20%28USA%29.png",
                          "https://www.mamedb.com/marquees/mslug.png"})
        probe(net, QString::fromLatin1(u));
    QStringList statuses;
    const ArtReport r = runJobs(net, ledger, jobs, src, 20000, &statuses);
    std::printf("real: %d looked for, %d saved, %d not found, %d provider-down/limited, %d network, %d TLS, %d timeout, %d bad image, %d requests\n",
                r.jobs, r.saved, r.notFound, r.providerDown + r.rateLimited, r.network, r.tls, r.timeout, r.bad, r.requests);
    for (const QString& d : r.down) std::printf("real: gave up on %s\n", qPrintable(d));
    for (const auto& j : jobs) {
        const bool ok = validFile(j.savePath);
        const auto* e = ledger.find(j.key.toStdString(), j.kind.toStdString());
        std::printf("real:   %-14s %-8s %s%s%s\n", qPrintable(j.key), qPrintable(j.kind), ok ? "SAVED" : "none",
                    e ? " -> " : "", e ? art::outcomeName(e->outcome) : "");
        if (e) std::printf("real:       %s: %s\n", e->provider.c_str(), e->detail.c_str());
    }
    std::printf("real: summary: %s\n", qPrintable(ArtworkFetcher::summary(r)));
    // The run itself must have worked: at least the libretro pictures arrive when the runner has the internet.
    CHECK(validFile(dir + "/downloaded/logos/pacman.png"), "Pac-Man's logo is found, saved and decodes");
    CHECK(r.saved > 0, "at least one real picture was downloaded, saved and decodes");
    int decodable = 0;
    for (const auto& j : jobs) decodable += validFile(j.savePath) ? 1 : 0;
    CHECK(decodable == r.saved, "every saved file is a valid image");
}

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    QString mock, tls;
    bool real = false;
    const QStringList a = app.arguments();
    for (int i = 1; i < a.size(); ++i) {
        if (a[i] == QLatin1String("--mock") && i + 1 < a.size()) mock = a[++i];
        else if (a[i] == QLatin1String("--tls") && i + 1 < a.size()) tls = a[++i];
        else if (a[i] == QLatin1String("--real")) real = true;
    }
    if (!mock.isEmpty()) mockTests(mock, tls);
    if (real) realTests();
    std::printf("%s\n", g_fail == 0 ? "ALL OK" : "FAILED");
    return g_fail == 0 ? 0 : 1;
}

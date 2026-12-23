// SPDX-License-Identifier: GPL-3.0-or-later
#include "backend.hpp"

#include "art_cache.hpp"
#include "zen1/high_scores.hpp"
#include "zen1/arcade_art.hpp"
#include "zen1/artwork_id.hpp"

#include <cstdio>
#include "zen1/input/menu_nav.hpp"
#include "zen1/input/sfx_policy.hpp"

#include "zen1/data_root.hpp"
#include "zen1/input/assignment.hpp"
#include "zen1/input/bindings.hpp"
#include "zen1/collections.hpp"
#include "zen1/log.hpp"
#include "zen1/settings.hpp"
#include "zen1/version.hpp"

#include <QCoreApplication>
#include <QFont>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QThreadPool>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QMap>
#include <QSet>
#include <QUrl>

#include <algorithm>

namespace {

const char* const kStepNames[7] = {"LIGHT PUNCH (LP)", "MEDIUM PUNCH (MP)", "HEAVY PUNCH (HP)",
                                   "LIGHT KICK (LK)", "MEDIUM KICK (MK)", "HEAVY KICK (HK)",
                                   "PLAYER BUTTON (coin / start)"};

zen1::Settings loadSettings(const QString& f) {
    zen1::Settings s;
    s.load(f.toStdString());
    return s;
}

}  // namespace

Backend::Backend(QObject* parent) : QObject(parent) {
    music_.prepare();  // render the menu loop in the background while the intro plays
    connect(&input_, &InputWatcher::assignmentChanged, this, &Backend::changed);
    connect(&input_, &InputWatcher::control, this, [this](int player, const QString& name) {
        deliverControl(player, name);
    });
    connect(&input_, &InputWatcher::captured, this, &Backend::onCaptured);
    connect(&input_, &InputWatcher::liveChanged, this, [this](int) { emit liveChanged(); });
    calTimer_.setInterval(16);
    connect(&calTimer_, &QTimer::timeout, this, &Backend::calibrationTick);
    holdTimer_.setInterval(50);
    connect(&holdTimer_, &QTimer::timeout, this, &Backend::checkExitHold);
    holdTimer_.start();
    connect(&input_, &InputWatcher::cancelRequested, this, &Backend::cancelCapture);
    // Capture: a press only Steam's virtual pad saw. A real panel's press
    // arrives on its own device within moments; if none does, explain.
    virtualHint_.setSingleShot(true);
    virtualHint_.setInterval(800);
    connect(&input_, &InputWatcher::virtualPress, this, [this](const QString&) {
        if (captureMode_ != CaptureMode::None) virtualHint_.start();
        captureTimeout_.start();
    });
    connect(&virtualHint_, &QTimer::timeout, this, [this] {
        if (captureMode_ == CaptureMode::None) return;
        const int at = capturePrompt_.indexOf(QStringLiteral("\n\nThat press came only"));
        capturePrompt_ = (at >= 0 ? capturePrompt_.left(at) : capturePrompt_) +
                         QStringLiteral("\n\nThat press came only through the Steam Deck / Steam's virtual controller, "
                                        "which Zen1 never assigns. Press a button on the arcade panel or controller itself. "
                                        "If it is plugged in and nothing happens, Steam Input may be hiding it: in Steam, "
                                        "Zen1 Arcade > Controller settings > Disable Steam Input.");
        emit captureChanged();
    });
    captureTimeout_.setSingleShot(true);
    captureTimeout_.setInterval(60000);
    connect(&captureTimeout_, &QTimer::timeout, this, [this] {
        if (captureMode_ != CaptureMode::None)
            finishCapture(QStringLiteral("No button was pressed on an arcade panel or controller for 60 seconds. Nothing was changed."));
    });
    gestureClock_.start();
    gestureTimer_.setInterval(10);
    connect(&gestureTimer_, &QTimer::timeout, this, &Backend::gestureTick);
    gestureTimer_.start();
    // New or removed game files are noticed while Zen1 runs.
    rescanTimer_.setSingleShot(true);
    rescanTimer_.setInterval(2500);
    connect(&gamesWatcher_, &QFileSystemWatcher::directoryChanged, this, [this] { rescanTimer_.start(); });
    connect(&rescanTimer_, &QTimer::timeout, this, [this] {
        if (engine_) { rescanAfterGame_ = true; return; }  // never while a game runs
        zen1::log::info("Games folder changed: rescanning");
        rescan();
    });
    // Panels plugged in (or re-enumerated, as a dock does) after Zen1 started
    // are picked up in the library without a restart. udev sets the device's
    // permissions a moment after the node appears, hence the short wait.
    devTimer_.setSingleShot(true);
    devTimer_.setInterval(1500);
    devWatcher_.addPath(QStringLiteral("/dev/input"));
    connect(&devWatcher_, &QFileSystemWatcher::directoryChanged, this, [this] { devTimer_.start(); });
    connect(&devTimer_, &QTimer::timeout, this, [this] {
        // A game reopens them when it ends; a capture when it finishes.
        if (engine_ || captureMode_ != CaptureMode::None) return;
        zen1::log::info("input: devices changed: reopening panels");
        input_.refresh(controlsFile_);
        emit changed();
    });
    artworkApply_.setSingleShot(true);
    artworkApply_.setInterval(400);
    connect(&artworkApply_, &QTimer::timeout, this, &Backend::applyArtwork);
    artworkRetry_.setSingleShot(true);
    artworkRetry_.setInterval(5 * 60 * 1000);
    connect(&artworkRetry_, &QTimer::timeout, this, [this] {
        if (settings().value(QStringLiteral("artworkDownload")).toBool()) startArtworkDownload(false);
    });
    fetcher_.setUserAgent(QStringLiteral("Zen1Arcade/") + version() + QStringLiteral(" (+https://github.com/0ryzin/Zen1Arcade-)"));
    connect(&fetcher_, &ArtworkFetcher::status, this, [this](const QString& t) {
        artworkStatus_ = t;
        emit artworkChanged();
    });
    connect(&fetcher_, &ArtworkFetcher::saved, this, [this](const QString&, const QString&) { artworkApply_.start(); });
    connect(&fetcher_, &ArtworkFetcher::finished, this, &Backend::artworkRunFinished);
    engineKill_.setSingleShot(true);
    connect(&engineKill_, &QTimer::timeout, this, [this] {
        // The engine said it was leaving but is still running: end it, so a
        // game never keeps running behind the library.
        if (engine_) {
            zen1::log::warn("engine did not exit in time: stopping it");
            engine_->kill();
        }
    });
}

Backend::~Backend() {
    QThreadPool::globalInstance()->waitForDone(3000);  // the picture warm-up
    if (artCache_) {
        const auto m = artworkStats();
        zen1::log::info("artwork cache: " + std::to_string(m.value(QStringLiteral("requests")).toULongLong()) + " requests, " +
                        std::to_string(m.value(QStringLiteral("memoryHits")).toULongLong()) + " from memory, " +
                        std::to_string(m.value(QStringLiteral("diskHits")).toULongLong()) + " from the thumbnail folder, " +
                        std::to_string(m.value(QStringLiteral("decodes")).toULongLong()) + " decoded from the originals");
    }
    if (engine_) {
        engine_->terminate();
        engine_->waitForFinished(2000);
    }
}

QString Backend::version() const { return QString::fromLatin1(zen1::kVersion); }

bool Backend::init(QString* error) {
    const zen1::DataPaths paths{zen1::defaultDataRoot()};
    const auto r = zen1::ensureDataRoot(paths.root);
    auto q = [](const std::filesystem::path& p) { return QString::fromStdString(p.string()); };
    dataRoot_ = q(paths.root);
    gamesDir_ = q(paths.games());
    configsDir_ = q(paths.configs());
    controlsFile_ = q(paths.controlsFile());
    settingsFile_ = q(paths.settingsFile());
    displayFile_ = q(paths.displayFile());
    {
        // 0.6.1: games are shown full screen with nothing round them. The
        // old default surround (the purple Zen1 neon frame) is switched off
        // once; it can still be chosen again in Settings.
        zen1::Settings d;
        d.load(paths.displayFile());
        if (!d.has("game.surround_v2")) {
            if (d.getString("game.bezel", "neon") == "neon") d.set("game.bezel", std::string("black"));
            d.set("game.surround_v2", true);
            d.save(paths.displayFile());
        }
    }
    libraryFile_ = q(paths.configs() / "library.toml");
    artworkDir_ = q(paths.artwork());
    loadArtworkLedger();
    if (engineDir_.isEmpty()) {
        // Installed / AppImage: next to the frontend. Build tree: ../engine.
        engineDir_ = qEnvironmentVariable("ZEN1_ENGINE_DIR", QCoreApplication::applicationDirPath());
        const QString buildTree = QCoreApplication::applicationDirPath() + QStringLiteral("/../engine");
        if (!QFileInfo(engineDir_ + QStringLiteral("/zen1-engine")).isExecutable() &&
            QFileInfo(buildTree + QStringLiteral("/zen1-engine")).isExecutable())
            engineDir_ = QDir(buildTree).canonicalPath();
    }
    if (!r.ok) {
        if (error) *error = QString::fromStdString(r.error);
        return false;
    }
    zen1::log::openSessionLog(paths.logs(), "frontend");
    zen1::log::info(std::string("zen1-arcade ") + zen1::kVersion + " data folder " + paths.root.string());

    QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (runtime.isEmpty()) runtime = QDir::tempPath();
    const QString sock = runtime + QStringLiteral("/zen1-arcade-%1.sock").arg(QCoreApplication::applicationPid());
    QLocalServer::removeServer(sock);
    server_.setSocketOptions(QLocalServer::UserAccessOption);
    if (!server_.listen(sock)) zen1::log::warn("engine link unavailable: " + server_.errorString().toStdString());
    connect(&server_, &QLocalServer::newConnection, this, [this] {
        QLocalSocket* sock = server_.nextPendingConnection();
        if (!sock) return;
        link_ = sock;
        connect(sock, &QLocalSocket::readyRead, this, [this, sock] {
            while (sock->canReadLine()) onEngineLine(QString::fromUtf8(sock->readLine()).trimmed());
        });
        connect(sock, &QLocalSocket::disconnected, this, [this, sock] {
            if (link_ == sock) link_ = nullptr;
            sock->deleteLater();
        });
    });

    gamesWatcher_.addPath(gamesDir_);
    for (const QFileInfo& d : QDir(gamesDir_).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) gamesWatcher_.addPath(d.absoluteFilePath());
    input_.refresh(controlsFile_);
    volume_ = zen1::input::volumePreset(static_cast<int>(loadSettings(settingsFile_).getInt("audio.volume", 100)));
    selectedSet_ = QString::fromStdString(loadSettings(libraryFile_).getString("ui.selected"));
    rescan();
    emit changed();
    emit settingsChanged();
    return true;
}

void Backend::setScreenInfo(const QString& s) {
    screenInfo_ = s;
    emit changed();
}

void Backend::setMessage(const QString& m) {
    message_ = m;
    emit changed();
}

// ---------------------------------------------------------------- library

void Backend::rescan() {
    QProcess p;
    p.start(engineDir_ + QStringLiteral("/zen1-engine"),
            {QStringLiteral("--scan"), QStringLiteral("--games-dir"), gamesDir_});
    if (!p.waitForFinished(15000) || p.exitCode() != 0) {
        setMessage(QStringLiteral("Could not read the game list from zen1-engine."));
        return;
    }
    const auto doc = QJsonDocument::fromJson(p.readAllStandardOutput());
    games_.clear();
    collections_.clear();
    for (const auto& c : doc.object().value(QStringLiteral("collections")).toArray()) collections_ << c.toString();
    for (const auto& v : doc.object().value(QStringLiteral("games")).toArray()) {
        QVariantMap g = v.toObject().toVariantMap();
        // The library shows the games that are actually in the Games folder.
        if (g.value(QStringLiteral("status")).toString() == QStringLiteral("missing")) continue;
        games_.push_back(g);
    }
    // One big alphabetical library; supported and unsupported together.
    nameCartridges();
    std::stable_sort(games_.begin(), games_.end(), [](const QVariant& a, const QVariant& b) {
        return a.toMap().value(QStringLiteral("title")).toString().compare(
                   b.toMap().value(QStringLiteral("title")).toString(), Qt::CaseInsensitive) < 0;
    });
    applyArtwork();
    watchGameFolders();
    if (settings().value(QStringLiteral("artworkDownload")).toBool()) startArtworkDownload(false);
}

// Folders created after start-up (new collections) are watched too.
void Backend::watchGameFolders() {
    if (gamesDir_.isEmpty()) return;
    QStringList want{gamesDir_};
    for (const QFileInfo& d : QDir(gamesDir_).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) want << d.absoluteFilePath();
    const QStringList have = gamesWatcher_.directories();
    for (const QString& d : want)
        if (!have.contains(d)) gamesWatcher_.addPath(d);
}

// ---------------------------------------------------------------- collections

void Backend::enterCollection(const QString& name) {
    if (!collections_.contains(name)) return;
    openCollection_ = name;
    buildLibrary();
}

void Backend::leaveCollection() {
    if (openCollection_.isEmpty()) return;
    const QString was = openCollection_;
    openCollection_.clear();
    buildLibrary();
    setSelectedSet(QStringLiteral("collection:") + was);  // back on the collection's tile
}

void Backend::buildLibrary() {
    // A collection renamed or deleted while open: back to the main library.
    if (!openCollection_.isEmpty() && !collections_.contains(openCollection_)) openCollection_.clear();
    items_.clear();
    collagesInUse_.clear();
    if (openCollection_.isEmpty()) {
        QMap<QString, QVariantList> members;  // sorted by folder name
        QVariantList loose;
        for (const auto& v : games_) {
            const QString c = v.toMap().value(QStringLiteral("collection")).toString();
            if (c.isEmpty() || !collections_.contains(c)) loose << v;
            else members[c] << v;
        }
        for (auto it = members.cbegin(); it != members.cend(); ++it) {
            QVariantMap tile;
            tile[QStringLiteral("kind")] = QStringLiteral("collection");
            tile[QStringLiteral("set")] = QStringLiteral("collection:") + it.key();
            tile[QStringLiteral("collection")] = it.key();
            tile[QStringLiteral("title")] = it.key();
            tile[QStringLiteral("status")] = QStringLiteral("collection");
            tile[QStringLiteral("count")] = static_cast<int>(it.value().size());
            QStringList titles, systems;
            for (const auto& g : it.value()) {
                titles << g.toMap().value(QStringLiteral("title")).toString();
                const QString sys = g.toMap().value(QStringLiteral("system")).toString();
                if (!sys.isEmpty() && !systems.contains(sys)) systems << sys;
            }
            tile[QStringLiteral("titles")] = titles;
            QStringList sets;
            for (const auto& g : it.value()) sets << g.toMap().value(QStringLiteral("set")).toString();
            tile[QStringLiteral("sets")] = sets;
            tile[QStringLiteral("systems")] = systems;
            const QString collage = collageFor(it.key(), it.value());
            tile[QStringLiteral("artwork")] = collage.isEmpty() ? QString() : QUrl::fromLocalFile(collage).toString();
            items_ << tile;
        }
        items_ << loose;
        // Collages no collection uses any more (folder renamed, games changed).
        const QDir dir(artworkDir_ + QStringLiteral("/collections"));
        for (const QFileInfo& f : dir.entryInfoList({QStringLiteral("*.png")}, QDir::Files))
            if (!collagesInUse_.contains(f.absoluteFilePath())) QFile::remove(f.absoluteFilePath());
    } else {
        for (const auto& v : games_)
            if (v.toMap().value(QStringLiteral("collection")).toString() == openCollection_) items_ << v;
    }
    emit libraryChanged();
}

// The collection's tile: up to four games' artwork in one square picture,
// made once and kept in Artwork/collections/ under a name made from what is
// in it, so it is redrawn only when the games or their artwork change.
QString Backend::collageFor(const QString& name, const QVariantList& members) {
    if (artworkDir_.isEmpty()) return {};
    std::vector<bool> hasArt;
    QStringList files;
    for (const auto& v : members) {
        const QString url = v.toMap().value(QStringLiteral("artwork")).toString();
        const QString f = url.isEmpty() ? QString() : QUrl(url).toLocalFile();
        files << f;
        hasArt.push_back(!f.isEmpty() && QFileInfo::exists(f));
    }
    const auto choice = zen1::collections::collageChoice(hasArt);
    std::vector<zen1::collections::CollagePart> parts;
    for (int i : choice) {
        const QVariantMap g = members[i].toMap();
        const QFileInfo fi(files[i]);
        zen1::collections::CollagePart part;
        part.set = g.value(QStringLiteral("set")).toString().toStdString();
        part.title = g.value(QStringLiteral("title")).toString().toStdString();
        part.artwork = files[i].isEmpty() ? std::string() : fi.absoluteFilePath().toStdString();
        part.artworkTime = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
        part.artworkSize = fi.exists() ? fi.size() : 0;
        parts.push_back(std::move(part));
    }
    QDir().mkpath(artworkDir_ + QStringLiteral("/collections"));
    const QString out = artworkDir_ + QStringLiteral("/collections/") +
                        QString::fromStdString(zen1::collections::collageKey(name.toStdString(), parts)) + QStringLiteral(".png");
    collagesInUse_ << QFileInfo(out).absoluteFilePath();
    if (QFileInfo::exists(out)) return out;

    constexpr int kSize = 512;
    QImage img(kSize, kSize, QImage::Format_RGB32);
    img.fill(QColor(0x07, 0x06, 0x0f));
    QPainter p(&img);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setRenderHint(QPainter::Antialiasing);
    const auto panels = zen1::collections::collageLayout(static_cast<int>(choice.size()));
    for (size_t k = 0; k < panels.size(); ++k) {
        const int i = choice[k];
        const auto& r = panels[k];
        const QRectF cell(r.x * kSize, r.y * kSize, r.w * kSize, r.h * kSize);
        p.save();
        p.setClipRect(cell);
        QImage art;
        if (hasArt[static_cast<size_t>(i)]) art.load(files[i]);
        if (!art.isNull()) {
            // As on a game card: a darkened, cropped copy behind the whole picture.
            const QImage bg = art.scaled(cell.size().toSize(), Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            p.setOpacity(0.35);
            p.drawImage(QPointF(cell.x() + (cell.width() - bg.width()) / 2, cell.y() + (cell.height() - bg.height()) / 2), bg);
            p.setOpacity(1.0);
            const auto fit = zen1::collections::fitInside(art.width(), art.height(),
                                                          {cell.x() + 4, cell.y() + 4, cell.width() - 8, cell.height() - 8});
            p.drawImage(QRectF(fit.x, fit.y, fit.w, fit.h), art);
        } else {
            // Zen1's own marquee for a game without artwork (as GameCard draws it).
            const QVariantMap g = members[i].toMap();
            const QString sys = g.value(QStringLiteral("system")).toString();
            const QColor hue = sys.contains(QStringLiteral("CPS")) ? QColor(0x2a, 0x12, 0x68)
                               : sys.contains(QStringLiteral("Pac-Man")) ? QColor(0x3a, 0x2a, 0x00)
                                                                          : QColor(0x16, 0x14, 0x2a);
            QLinearGradient grad(cell.topLeft(), cell.bottomLeft());
            grad.setColorAt(0, hue);
            grad.setColorAt(1, QColor(0x05, 0x04, 0x0f));
            p.fillRect(cell, grad);
            const QRectF sun(cell.center().x() - cell.width() / 4, cell.y() + cell.height() * 0.46, cell.width() / 2, cell.width() / 4);
            p.fillRect(sun, QColor(0xff, 0x3c, 0xc8));
            for (int s = 0; s < 5; ++s)
                p.fillRect(QRectF(sun.x(), sun.y() + sun.height() * (0.3 + s * 0.15), sun.width(), 2 + s), hue);
            for (int s = 0; s < 6; ++s) {
                p.setOpacity(0.3 + s * 0.1);
                p.fillRect(QRectF(cell.x(), cell.y() + cell.height() * (0.72 + s * s * 0.008), cell.width(), 2), QColor(0x29, 0xe6, 0xff));
            }
            p.setOpacity(1.0);
            QFont f(QStringLiteral("Pixelify Sans"));
            f.setBold(true);
            f.setPixelSize(std::max(14, static_cast<int>(cell.width() / 9)));
            p.setFont(f);
            p.setPen(QColor(0xf2, 0xf0, 0xff));
            p.drawText(cell.adjusted(10, 12, -10, -cell.height() * 0.5), Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
                       g.value(QStringLiteral("title")).toString().toUpper());
        }
        p.restore();
    }
    // Thin dividers between the panels.
    p.setPen(QPen(QColor(0, 0, 0), 4));
    for (const auto& r : panels) p.drawRect(QRectF(r.x * kSize, r.y * kSize, r.w * kSize, r.h * kSize));
    p.end();
    if (!img.save(out)) return {};
    return out;
}

// Images for a game, best first: the user's own files, then downloaded ones.
QStringList Backend::artworkCandidates(const QString& set) const {
    QStringList out;
    const QString key = artKey(set);
    const QStringList exts = {QStringLiteral(".png"), QStringLiteral(".jpg")};
    // The user's own choice always wins: kept under the game's content key, or (before) its set id.
    for (const QString& dir : QStringList{key, set})
        for (const QString& ext : {QStringLiteral(".png"), QStringLiteral(".jpg"), QStringLiteral(".jpeg"), QStringLiteral(".webp")}) {
            const QString f = artworkDir_ + QLatin1Char('/') + dir + QStringLiteral("/custom") + ext;
            if (QFileInfo::exists(f) && !out.contains(f)) out << f;
        }
    for (const QString& kind : {QStringLiteral("card"), QStringLiteral("flyer"), QStringLiteral("boxart"),
                                QStringLiteral("title"), QStringLiteral("snap"), QStringLiteral("marquee")})
        for (const QString& ext : exts) {
            const QString f = artworkDir_ + QLatin1Char('/') + set + QLatin1Char('/') + kind + ext;
            if (QFileInfo::exists(f)) out << f;
        }
    for (const QString& ext : exts)
        if (QFileInfo::exists(artworkDir_ + QLatin1Char('/') + set + ext)) out << artworkDir_ + QLatin1Char('/') + set + ext;
    // Downloaded, by content key (and the older set-id names). "logos": the official logo (consoles'
    // Named_Logos, arcade marquees); shown first when SETUP asks for logos on the cards.
    QStringList logos, others;
    for (const QString& kind : {QStringLiteral("flyers"), QStringLiteral("titles"), QStringLiteral("ingames"),
                                QStringLiteral("marquees"), QStringLiteral("logos")})
        for (const QString& name : QStringList{key, set}) {
            const QString f = artworkDir_ + QStringLiteral("/downloaded/") + kind + QLatin1Char('/') + name + QStringLiteral(".png");
            if (artFileGood(f) && !out.contains(f) && !others.contains(f) && !logos.contains(f))
                (kind == QStringLiteral("logos") ? logos : others) << f;
        }
    out << (logoFirst_ ? logos + others : others + logos);
    return out;
}

// The game's content key (its control-profile key: MAME set, cartridge CRC, disc serial): artwork found
// for it stays with the game when its file is renamed or moved.
QString Backend::artKey(const QString& set) const {
    if (auto it = artKeys_.constFind(set); it != artKeys_.constEnd()) return it.value();
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        if (g.value(QStringLiteral("set")).toString() != set) continue;
        const QString k = g.value(QStringLiteral("profile")).toString();
        return k.isEmpty() ? set : k;
    }
    return set;
}

void Backend::refreshArtKeys() {
    artKeys_.clear();
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        const QString k = g.value(QStringLiteral("profile")).toString();
        artKeys_.insert(g.value(QStringLiteral("set")).toString(), k.isEmpty() ? g.value(QStringLiteral("set")).toString() : k);
    }
    logoFirst_ = loadSettings(settingsFile_).getString("library.card_art", "boxart") == "logo";
}

void Backend::applyArtwork() {
    refreshArtKeys();
    const auto lib = loadSettings(libraryFile_);
    for (auto& v : games_) {
        QVariantMap g = v.toMap();
        const QString set = g.value(QStringLiteral("set")).toString();
        const QStringList c = artworkCandidates(set);
        QString chosen = QString::fromStdString(lib.getString("artwork." + artKey(set).toStdString()));
        if (chosen.isEmpty()) chosen = QString::fromStdString(lib.getString("artwork." + set.toStdString()));
        QString art = c.isEmpty() ? QString() : c.first();
        for (const QString& f : c)
            if (!chosen.isEmpty() && f.endsWith(chosen)) art = f;
        g.insert(QStringLiteral("artwork"), art.isEmpty() ? QString() : QUrl::fromLocalFile(art).toString());
        g.insert(QStringLiteral("artworkCount"), static_cast<int>(c.size()));
        v = g;
    }
    emit gamesChanged();
    buildLibrary();
    warmThumbnails();
}

void Backend::nextArtwork(const QString& set) {
    if (set.startsWith(QStringLiteral("collection:"))) {
        setMessage(QStringLiteral("A collection's picture is made from its games' artwork."));
        return;
    }
    const QStringList c = artworkCandidates(set);
    if (c.size() < 2) {
        setMessage(c.isEmpty() ? QStringLiteral("No artwork for this game yet.")
                               : QStringLiteral("This game has only one image."));
        return;
    }
    auto lib = loadSettings(libraryFile_);
    QString chosen = QString::fromStdString(lib.getString("artwork." + artKey(set).toStdString()));
    if (chosen.isEmpty()) chosen = QString::fromStdString(lib.getString("artwork." + set.toStdString()));
    qsizetype i = 0;
    for (qsizetype k = 0; k < c.size(); ++k)
        if (!chosen.isEmpty() && c[k].endsWith(chosen)) i = k;
    const QString next = c[(i + 1) % c.size()];
    lib.remove("artwork." + set.toStdString());
    lib.set("artwork." + artKey(set).toStdString(), QDir(artworkDir_).relativeFilePath(next).toStdString());
    lib.save(libraryFile_.toStdString());
    applyArtwork();
}

void Backend::resetArtwork(const QString& set) {
    if (set.startsWith(QStringLiteral("collection:"))) {
        setMessage(QStringLiteral("A collection's picture is made from its games' artwork."));
        return;
    }
    auto lib = loadSettings(libraryFile_);
    lib.remove("artwork." + set.toStdString());
    lib.remove("artwork." + artKey(set).toStdString());
    lib.save(libraryFile_.toStdString());
    bool removed = false;
    for (const QString& dir : QStringList{artKey(set), set})
        for (const QString& ext : {QStringLiteral(".png"), QStringLiteral(".jpg"), QStringLiteral(".jpeg"), QStringLiteral(".webp")})
            removed = QFile::remove(artworkDir_ + QLatin1Char('/') + dir + QStringLiteral("/custom") + ext) || removed;
    applyArtwork();
    setMessage(removed ? QStringLiteral("Your own image was removed: automatic artwork is back.")
                       : QStringLiteral("Artwork reset to automatic."));
}

QVariantList Backend::imageFiles() const {
    QFileInfoList all;
    const QString home = QDir::homePath();
    const QStringList dirs = {artworkDir_ + QStringLiteral("/import"),
                              QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
                              QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
                              QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)};
    const QStringList filters = {QStringLiteral("*.png"), QStringLiteral("*.jpg"), QStringLiteral("*.jpeg"), QStringLiteral("*.webp"),
                                 QStringLiteral("*.PNG"), QStringLiteral("*.JPG"), QStringLiteral("*.JPEG")};
    for (const QString& d : dirs) {
        if (d.isEmpty()) continue;
        all += QDir(d).entryInfoList(filters, QDir::Files | QDir::Readable, QDir::Time);
    }
    std::sort(all.begin(), all.end(), [](const QFileInfo& a, const QFileInfo& b) { return a.lastModified() > b.lastModified(); });
    QVariantList out;
    for (const QFileInfo& f : all) {
        if (out.size() >= 120) break;
        QVariantMap m;
        m[QStringLiteral("path")] = f.absoluteFilePath();
        m[QStringLiteral("url")] = QUrl::fromLocalFile(f.absoluteFilePath()).toString();
        m[QStringLiteral("name")] = f.fileName();
        QString where = f.absolutePath();
        if (where.startsWith(home)) where = QStringLiteral("~") + where.mid(home.size());
        m[QStringLiteral("folder")] = where;
        out << m;
    }
    return out;
}

void Backend::setCustomArtwork(const QString& set, const QString& file) {
    if (set.startsWith(QStringLiteral("collection:"))) {
        setMessage(QStringLiteral("A collection's picture is made from its games' artwork."));
        return;
    }
    if (set.isEmpty() || !QFileInfo(file).isFile()) return;
    const QString dir = artworkDir_ + QLatin1Char('/') + artKey(set);
    QDir().mkpath(dir);
    for (const QString& d : QStringList{dir, artworkDir_ + QLatin1Char('/') + set})
        for (const QString& ext : {QStringLiteral(".png"), QStringLiteral(".jpg"), QStringLiteral(".jpeg"), QStringLiteral(".webp")})
            QFile::remove(d + QStringLiteral("/custom") + ext);
    const QString ext = QFileInfo(file).suffix().toLower();
    if (!QFile::copy(file, dir + QStringLiteral("/custom.") + ext)) {
        setMessage(QStringLiteral("Could not copy that image."));
        return;
    }
    auto lib = loadSettings(libraryFile_);
    lib.remove("artwork." + set.toStdString());
    lib.remove("artwork." + artKey(set).toStdString());
    lib.save(libraryFile_.toStdString());
    applyArtwork();
    setMessage(QStringLiteral("Your image is now this game's artwork. Reset it in SETUP to go back to automatic."));
}

void Backend::refreshArtwork(const QString& set) {
    if (set.startsWith(QStringLiteral("collection:"))) {
        setMessage(QStringLiteral("A collection's picture is made from its games' artwork."));
        return;
    }
    for (const QString& kind : {QStringLiteral("flyers"), QStringLiteral("titles"), QStringLiteral("ingames"),
                                QStringLiteral("marquees"), QStringLiteral("logos")})
        for (const QString& name : QStringList{artKey(set), set})
            QFile::remove(artworkDir_ + QStringLiteral("/downloaded/") + kind + QLatin1Char('/') + name + QStringLiteral(".png"));
    for (const char* kind : {"flyers", "titles", "ingames", "logos"}) {
        ledger_.clear(artKey(set).toStdString(), kind);
        ledger_.clear(set.toStdString(), kind);
    }
    auto reg = loadSettings(artworkRegistryFile());
    reg.remove("names." + artKey(set).toStdString());
    reg.save(artworkRegistryFile().toStdString());
    nameCartridges();  // a cartridge's built-in name went with the line above: without it only the file name is left
    applyArtwork();
    downloadArtwork();
    setMessage(QStringLiteral("Looking for artwork online again."));
}

// ---------------------------------------------------------------- artwork downloads

QString Backend::artworkLedgerFile() const { return dataRoot_ + QStringLiteral("/Metadata/artwork-ledger.tsv"); }

// A cached picture is good when it is complete (checked from its two ends, once per version of the file).
bool Backend::artFileGood(const QString& path) const {
    const QFileInfo fi(path);
    if (!fi.exists() || fi.size() < 64) return false;
    const auto stamp = qMakePair(static_cast<qint64>(fi.size()), fi.lastModified().toMSecsSinceEpoch());
    if (auto it = goodFiles_.constFind(path); it != goodFiles_.constEnd() && it.value() == stamp) return true;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = f.read(64);
    f.seek(fi.size() - 32);
    const QByteArray tail = f.read(32);
    if (!zen1::artwork::looksCompleteFromEnds(std::string_view(head.constData(), static_cast<size_t>(head.size())),
                                              std::string_view(tail.constData(), static_cast<size_t>(tail.size())),
                                              static_cast<std::uint64_t>(fi.size())))
        return false;
    goodFiles_.insert(path, stamp);
    return true;
}

// Older versions marked "not found" with an empty file and never looked again for 30 days. Those become
// ledger entries (so they are retried on the new schedule); damaged files are removed so they are fetched again.
void Backend::loadArtworkLedger() {
    ledger_.load(artworkLedgerFile().toStdString());
    if (artworkDir_.isEmpty()) return;
    bool changed = false;
    for (const QString& kind : {QStringLiteral("flyers"), QStringLiteral("titles"), QStringLiteral("ingames"),
                                QStringLiteral("marquees"), QStringLiteral("logos")}) {
        const QDir dir(artworkDir_ + QStringLiteral("/downloaded/") + kind);
        for (const QFileInfo& fi : dir.entryInfoList({QStringLiteral("*.png")}, QDir::Files)) {
            if (fi.size() != 0) continue;
            const QString key = fi.completeBaseName();
            ledger_.record(key.toStdString(), (kind == QStringLiteral("marquees") ? QStringLiteral("logos") : kind).toStdString(),
                           zen1::artwork::Outcome::NotFound, "earlier version", "empty marker",
                           fi.lastModified().toSecsSinceEpoch());
            QFile::remove(fi.absoluteFilePath());
            changed = true;
        }
    }
    if (changed) ledger_.save(artworkLedgerFile().toStdString());
}

ArtSources Backend::artworkSources() const {
    const auto st = loadSettings(settingsFile_);
    ArtSources s = defaultArtSources();
    auto pick = [&st](QString& into, const char* key) {
        const std::string v = st.getString(key, "");
        if (!v.empty()) into = QString::fromStdString(v);
    };
    pick(s.arcade, "artwork.source");
    pick(s.arcadeThumbs, "artwork.arcade_thumbs_source");
    pick(s.console, "artwork.console_source");
    pick(s.consoleMirror, "artwork.mirror_source");
    pick(s.dat, "artwork.dat_source");
    pick(s.arcadeNames, "artwork.arcade_names_source");
    return s;
}

void Backend::downloadArtwork() { startArtworkDownload(true); }  // "Download missing artwork now"

void Backend::startArtworkDownload(bool userRequested) {
    if (fetcher_.running()) {
        artworkRerun_ = true;  // games or settings changed meanwhile: once more when this run ends
        if (userRequested) {
            artworkStatus_ = QStringLiteral("Artwork download already running.");
            emit artworkChanged();
        }
        return;
    }
    artworkRetry_.stop();
    refreshArtKeys();
    artworkForce_ = userRequested;
    QList<ArtJob> dats;
    QStringList seen;
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        if (!g.contains(QStringLiteral("year")) && g.value(QStringLiteral("status")).toString() == QStringLiteral("unsupported"))
            continue;  // unrecognised file: no name to look up
        const QString console = g.value(QStringLiteral("console")).toString();
        const QString key = artKey(g.value(QStringLiteral("set")).toString());
        if (console.isEmpty() || g.value(QStringLiteral("crcs")).toList().isEmpty() || !registeredName(key).isEmpty() ||
            zen1::artwork::datSystemName(console.toStdString()).empty())
            continue;
        if (resolveConsoleNames(console) || seen.contains(console)) continue;
        if (!ledger_.due(("list-" + console).toStdString(), "dat", QDateTime::currentSecsSinceEpoch(), userRequested)) continue;
        seen << console;
        ArtJob j;
        j.dat = true;
        j.datConsole = console;
        j.datName = QString::fromStdString(zen1::artwork::datSystemName(console.toStdString()));
        j.datFile = dataRoot_ + QStringLiteral("/Metadata/no-intro/") + console + QStringLiteral(".dat");
        j.key = j.set = console;
        dats << j;
    }
    // Arcade games: libretro's "MAME" pictures are named after MAME's descriptions; a name list gives them by set.
    bool arcadeUnnamed = false;
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        if (g.contains(QStringLiteral("console")) || (!g.contains(QStringLiteral("year")) && g.value(QStringLiteral("status")).toString() == QStringLiteral("unsupported")))
            continue;
        const std::string set = g.value(QStringLiteral("set")).toString().toStdString();
        if (!zen1::artwork::arcadeArtFile(set, "flyers").empty() || !zen1::artwork::arcadeArtFile(set, "logos").empty())
            continue;  // its pictures' exact names are built in: the list has nothing to add
        if (registeredName(artKey(g.value(QStringLiteral("set")).toString())).isEmpty()) arcadeUnnamed = true;
    }
    if (arcadeUnnamed && !resolveArcadeNames() &&
        ledger_.due("list-arcade", "dat", QDateTime::currentSecsSinceEpoch(), userRequested)) {
        ArtJob j;
        j.dat = true;
        j.datConsole = QStringLiteral("arcade");
        j.datName = QStringLiteral("arcade");
        j.datFile = arcadeNamesFile();
        j.key = j.set = QStringLiteral("arcade");
        dats << j;
    }
    artworkDatTried_.clear();
    for (const auto& d : dats) artworkDatTried_ << d.datConsole;
    artworkPhase_ = dats.isEmpty() ? 2 : 1;
    if (dats.isEmpty()) return runArtworkPictures();
    artworkStatus_ = QStringLiteral("Identifying games (No-Intro lists)");
    emit artworkChanged();
    fetcher_.run(dats, artworkSources());
}

void Backend::runArtworkPictures() {
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    static const QStringList kinds = {QStringLiteral("flyers"), QStringLiteral("logos"), QStringLiteral("titles"), QStringLiteral("ingames")};
    // What the card shows comes first (box art, logos), then title screens and snapshots.
    QList<ArtJob> byKind[4];
    int have = 0, waiting = 0;
    QSet<QString> queued;
    static const QMap<QString, QString> repos = {
        {QStringLiteral("nes"), QStringLiteral("Nintendo_-_Nintendo_Entertainment_System")},
        {QStringLiteral("snes"), QStringLiteral("Nintendo_-_Super_Nintendo_Entertainment_System")},
        {QStringLiteral("gb"), QStringLiteral("Nintendo_-_Game_Boy")},
        {QStringLiteral("gbc"), QStringLiteral("Nintendo_-_Game_Boy_Color")},
        {QStringLiteral("sms"), QStringLiteral("Sega_-_Master_System_-_Mark_III")},
        {QStringLiteral("gg"), QStringLiteral("Sega_-_Game_Gear")},
        {QStringLiteral("sg1000"), QStringLiteral("Sega_-_SG-1000")},
        {QStringLiteral("md"), QStringLiteral("Sega_-_Mega_Drive_-_Genesis")},
        {QStringLiteral("pce"), QStringLiteral("NEC_-_PC_Engine_-_TurboGrafx_16")},
        {QStringLiteral("gba"), QStringLiteral("Nintendo_-_Game_Boy_Advance")},
        {QStringLiteral("n64"), QStringLiteral("Nintendo_-_Nintendo_64")},
        {QStringLiteral("a2600"), QStringLiteral("Atari_-_2600")},
        {QStringLiteral("a7800"), QStringLiteral("Atari_-_7800")},
        {QStringLiteral("32x"), QStringLiteral("Sega_-_32X")},
        {QStringLiteral("ps2"), QStringLiteral("Sony_-_PlayStation_2")},
    };
    // A newer built-in list of arcade pictures: what was "not found" before (Pac-Man's logo) is looked for now.
    const auto* listed = ledger_.find("arcade-art-list", "version");
    if (!listed || listed->detail != zen1::artwork::arcadeArtVersion()) {
        for (const auto& v : games_) {
            const QVariantMap g = v.toMap();
            if (g.contains(QStringLiteral("console"))) continue;
            const std::string set = g.value(QStringLiteral("set")).toString().toStdString();
            for (const QString& kind : kinds)
                if (!zen1::artwork::arcadeArtFile(set, kind.toStdString()).empty()) ledger_.clear(artKey(QString::fromStdString(set)).toStdString(), kind.toStdString());
        }
        ledger_.record("arcade-art-list", "version", zen1::artwork::Outcome::NotFound, "built-in", zen1::artwork::arcadeArtVersion(), now);
    }
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        if (!g.contains(QStringLiteral("year")) && g.value(QStringLiteral("status")).toString() == QStringLiteral("unsupported"))
            continue;
        const QString set = g.value(QStringLiteral("set")).toString();
        const QString key = artKey(set);
        const QString console = g.value(QStringLiteral("console")).toString();
        QString name;
        QString system;
        if (!console.isEmpty()) {
            system = repos.value(console);
            if (system.isEmpty()) continue;  // no picture collection for this system
            // The official No-Intro name when the cartridge was identified by its CRC, else the file's name.
            name = registeredName(key);
            if (name.isEmpty()) name = g.value(QStringLiteral("romName")).toString();
            if (name.isEmpty()) continue;
        }
        for (int k = 0; k < 4; ++k) {
            const QString& kind = kinds[k];
            const QString f = artworkDir_ + QStringLiteral("/downloaded/") + kind + QLatin1Char('/') + key + QStringLiteral(".png");
            if (QFileInfo::exists(f)) {
                if (artFileGood(f)) { ++have; continue; }  // a valid copy is never fetched again
                zen1::log::warn("artwork: " + f.toStdString() + " is damaged: fetching it again");
                QFile::remove(f);
                goodFiles_.remove(f);
            }
            if (!ledger_.due(key.toStdString(), kind.toStdString(), now, artworkForce_)) { ++waiting; continue; }
            if (queued.contains(key + QLatin1Char('|') + kind)) continue;  // the same game under two file names
            queued.insert(key + QLatin1Char('|') + kind);
            ArtJob j;
            j.key = key;
            j.set = set;
            j.kind = kind;
            j.title = g.value(QStringLiteral("title")).toString();
            if (console.isEmpty()) {  // arcade: MAME's description names libretro's picture; else our own title
                const QString d = registeredName(key);
                if (!d.isEmpty()) j.title = d;
            }
            j.name = name;
            j.arcade = console.isEmpty();
            j.system = console.isEmpty() ? QStringLiteral("MAME") : system;
            j.savePath = f;
            byKind[k] << j;
        }
    }
    QList<ArtJob> jobs;
    for (auto& l : byKind) jobs << l;
    artworkHave_ = have;
    artworkWaiting_ = waiting;
    artworkPhase_ = 2;
    if (jobs.isEmpty()) {
        artworkStatus_ = QStringLiteral("Artwork already available locally (%1 pictures)%2.").arg(have)
                             .arg(waiting > 0 ? QStringLiteral("; %1 with no match will be checked again later").arg(waiting) : QString());
        zen1::log::info("artwork: nothing to download: " + std::to_string(have) + " on disk, " + std::to_string(waiting) + " not due");
        ledger_.save(artworkLedgerFile().toStdString());
        emit artworkChanged();
        return;
    }
    artworkStatus_ = QStringLiteral("Searching for artwork (%1 pictures)").arg(jobs.size());
    emit artworkChanged();
    fetcher_.run(jobs, artworkSources());
}

void Backend::artworkRunFinished(const ArtReport& r) {
    ledger_.save(artworkLedgerFile().toStdString());
    if (artworkPhase_ == 1) {  // the No-Intro lists are in: name the games, then fetch the pictures
        datCache_.clear();
        for (const QString& c : QStringList{QStringLiteral("nes"), QStringLiteral("snes"), QStringLiteral("gb"), QStringLiteral("gbc"),
                                            QStringLiteral("sms"), QStringLiteral("gg"), QStringLiteral("sg1000"), QStringLiteral("md"),
                                            QStringLiteral("pce"), QStringLiteral("gba"), QStringLiteral("n64"), QStringLiteral("a2600"),
                                            QStringLiteral("a7800"), QStringLiteral("32x"), QStringLiteral("ps2")})
            resolveConsoleNames(c);
        const qint64 now = QDateTime::currentSecsSinceEpoch();
        const auto why = r.worst == zen1::artwork::Outcome::Saved ? zen1::artwork::Outcome::NotFound : r.worst;
        if (!QFileInfo(arcadeNamesFile()).exists()) ledger_.record("list-arcade", "dat", why, "libretro-database", "name list not available", now);
        else { ledger_.clear("list-arcade", "dat"); resolveArcadeNames(); }
        for (const QString& c : artworkDatTried_)  // a console's list that is still missing: not asked again at once
            if (c != QStringLiteral("arcade") && !QFileInfo(dataRoot_ + QStringLiteral("/Metadata/no-intro/") + c + QStringLiteral(".dat")).exists())
                ledger_.record(("list-" + c).toStdString(), "dat", why, "libretro-database", "name list not available", now);
        artworkDatProblem_ = r.anyProblem() ? ArtworkFetcher::summary(r) : QString();
        return runArtworkPictures();
    }
    applyArtwork();
    QString text = ArtworkFetcher::summary(r);
    if (r.saved == 0 && !r.anyProblem() && r.notFound == 0)
        text = QStringLiteral("Artwork already available locally (%1 pictures).").arg(artworkHave_);
    else if (artworkHave_ > 0 && r.saved > 0)
        text += QStringLiteral(" %1 already on disk.").arg(artworkHave_);
    if (!artworkDatProblem_.isEmpty() && !r.anyProblem()) text += QStringLiteral(" (Game list: %1)").arg(artworkDatProblem_);
    artworkStatus_ = text;
    zen1::log::info("artwork: " + text.toStdString());
    emit artworkChanged();
    if (r.anyProblem() || r.stoppedEarly > 0) {
        // Not "offline": whatever it was is in the log. Look again later, a little less often each time.
        const auto delay = zen1::artwork::retryDelay(r.worst == zen1::artwork::Outcome::Saved ? zen1::artwork::Outcome::Network : r.worst,
                                                     ++artworkRetryCount_);
        artworkRetry_.setInterval(static_cast<int>(std::max<std::int64_t>(30, delay)) * 1000);
        artworkRetry_.start();
    } else {
        artworkRetryCount_ = 0;
    }
    if (artworkRerun_) {
        artworkRerun_ = false;
        QTimer::singleShot(500, this, [this] { startArtworkDownload(false); });
    }
}

QString Backend::arcadeNamesFile() const { return dataRoot_ + QStringLiteral("/Metadata/arcade-names.dat"); }

// Names every arcade game by its MAME description (kept in the registry under the set, so it lasts).
bool Backend::resolveArcadeNames() {
    const QFileInfo fi(arcadeNamesFile());
    if (!fi.exists() || fi.size() == 0 || fi.lastModified().daysTo(QDateTime::currentDateTime()) > 180) return false;
    if (arcadeNames_.empty()) {
        QFile f(fi.absoluteFilePath());
        if (!f.open(QIODevice::ReadOnly)) return false;
        arcadeNames_ = zen1::artwork::parseDatDescriptions(f.readAll().toStdString());
    }
    if (arcadeNames_.empty()) return false;
    auto reg = loadSettings(artworkRegistryFile());
    bool changed = false;
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        if (g.contains(QStringLiteral("console"))) continue;
        const QString key = artKey(g.value(QStringLiteral("set")).toString());
        if (!reg.getString("names." + key.toStdString()).empty()) continue;
        const auto it = arcadeNames_.find(key.toStdString());
        if (it == arcadeNames_.end()) continue;
        reg.set("names." + key.toStdString(), it->second);
        for (const char* kind : {"flyers", "titles", "ingames", "logos"}) ledger_.clear(key.toStdString(), kind);  // look again by this name
        changed = true;
        zen1::log::info("artwork: " + key.toStdString() + " is \"" + it->second + "\" (libretro-database)");
    }
    if (changed) {
        QDir().mkpath(dataRoot_ + QStringLiteral("/Metadata"));
        reg.save(artworkRegistryFile().toStdString());
    }
    return true;
}

QString Backend::artworkRegistryFile() const { return dataRoot_ + QStringLiteral("/Metadata/artwork-registry.toml"); }

QString Backend::registeredName(const QString& key) const {
    const auto reg = loadSettings(artworkRegistryFile());
    const std::string over = reg.getString("override." + key.toStdString());
    if (!over.empty()) return QString::fromStdString(over);
    return QString::fromStdString(reg.getString("names." + key.toStdString()));
}

// Names the library's cartridges from the list built into Zen1 (their CRC32, whatever the file is called): at once
// and without a connection. The name finds the artwork, and is the game's title. A cartridge the list does not have
// is looked up in the downloaded lists, as before.
void Backend::nameCartridges() {
    QSet<QString> wanted;
    for (const auto& v : games_)
        if (!v.toMap().value(QStringLiteral("crcs")).toList().isEmpty()) wanted << v.toMap().value(QStringLiteral("console")).toString();
    if (wanted.isEmpty()) return;
    QFile f(QStringLiteral(":/data/cartridge-names.tsv"));
    if (!f.open(QIODevice::ReadOnly)) return;
    const QByteArray data = f.readAll();
    QHash<QString, QHash<QByteArray, QString>> names;  // console -> crc -> name
    QString console;
    for (const QByteArray& line : data.split('\n')) {
        if (line.startsWith('@')) console = QString::fromLatin1(line.mid(1));
        else if (line.size() > 9 && line[8] == '\t' && wanted.contains(console)) names[console].insert(line.left(8), QString::fromUtf8(line.mid(9)));
    }
    auto reg = loadSettings(artworkRegistryFile());
    bool changed = false;
    // What an earlier version looked for under the file's own name ("pacman") and did not find is looked for again, once.
    const std::string version = QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex().toStdString();
    const auto* listed = ledger_.find("cartridge-names", "version");
    const bool newList = !listed || listed->detail != version;
    QHash<QString, QStringList> consolesByTitle;
    for (auto& v : games_) {
        QVariantMap g = v.toMap();
        const QString id = g.value(QStringLiteral("console")).toString();
        const std::string key = g.value(QStringLiteral("profile")).toString().toStdString();
        QString name;
        for (const auto& c : g.value(QStringLiteral("crcs")).toList())
            if (name.isEmpty()) name = names.value(id).value(c.toString().toLatin1());
        // A dump the list does not have, but whose program says what it is: that game's usual pictures.
        if (name.isEmpty() && g.value(QStringLiteral("family")).toString() == QStringLiteral("nes-namco-pacman"))
            name = QStringLiteral("Pac-Man (USA) (Namco)");
        if (!name.isEmpty()) {
            if (reg.getString("names." + key) != name.toStdString()) {
                reg.set("names." + key, name.toStdString());
                changed = true;
                zen1::log::info("artwork: " + key + " is \"" + name.toStdString() + "\" (built-in list, by CRC)");
                for (const char* kind : {"flyers", "titles", "ingames", "logos"}) ledger_.clear(key, kind);
            } else if (newList) {
                for (const char* kind : {"flyers", "titles", "ingames", "logos"}) ledger_.clear(key, kind);
            }
            // "Legend of Zelda, The (USA) (Rev 1)" -> "The Legend of Zelda"
            QString title = name.left(name.indexOf(QStringLiteral(" (")) < 0 ? name.size() : name.indexOf(QStringLiteral(" (")));
            for (const char* a : {"The", "A", "An"}) {
                const QString art = QStringLiteral(", ") + QString::fromLatin1(a);
                if (title.endsWith(art)) title = QString::fromLatin1(a) + QLatin1Char(' ') + title.chopped(art.size());
            }
            g.insert(QStringLiteral("title"), title);
            v = g;
        }
        if (g.value(QStringLiteral("status")).toString() != QStringLiteral("missing"))
            consolesByTitle[g.value(QStringLiteral("title")).toString().toLower()] << id;
    }
    // The same game for the arcade and for a console: the console one says which it is.
    for (auto& v : games_) {
        QVariantMap g = v.toMap();
        const QString id = g.value(QStringLiteral("console")).toString();
        if (id.isEmpty()) continue;
        const QString title = g.value(QStringLiteral("title")).toString();
        const QStringList all = consolesByTitle.value(title.toLower());
        if (std::all_of(all.begin(), all.end(), [&](const QString& c) { return c == id; })) continue;
        g.insert(QStringLiteral("title"), QStringLiteral("%1 (%2)").arg(title, id.toUpper()));
        v = g;
    }
    if (changed) {
        QDir().mkpath(dataRoot_ + QStringLiteral("/Metadata"));
        reg.save(artworkRegistryFile().toStdString());
    }
    if (newList) {
        ledger_.record("cartridge-names", "version", zen1::artwork::Outcome::NotFound, "built-in", version, QDateTime::currentSecsSinceEpoch());
        ledger_.save(artworkLedgerFile().toStdString());
    }
}

// Names every game of `console` from its cached No-Intro DAT. False when the DAT is not cached
// yet (or is older than 90 days): it is then downloaded first.
bool Backend::resolveConsoleNames(const QString& console) {
    const QString file = dataRoot_ + QStringLiteral("/Metadata/no-intro/") + console + QStringLiteral(".dat");
    const QFileInfo fi(file);
    if (!fi.exists() || fi.size() == 0 || fi.lastModified().daysTo(QDateTime::currentDateTime()) > 90) return false;
    if (!datCache_.contains(console)) {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly)) return false;
        datCache_.insert(console, zen1::artwork::parseDatCrcs(f.readAll().toStdString()));
    }
    const auto& dat = datCache_[console];
    auto reg = loadSettings(artworkRegistryFile());
    bool changed = false;
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        if (g.value(QStringLiteral("console")).toString() != console) continue;
        const QString key = artKey(g.value(QStringLiteral("set")).toString());
        if (!reg.getString("names." + key.toStdString()).empty()) continue;
        std::vector<std::uint32_t> crcs;
        for (const auto& c : g.value(QStringLiteral("crcs")).toList()) crcs.push_back(c.toString().toUInt(nullptr, 16));
        const auto name = zen1::artwork::nameForCrcs(dat, crcs);
        if (!name) continue;
        reg.set("names." + key.toStdString(), *name);
        changed = true;
        // Looked up before under the file's own name: look again under the official one.
        for (const char* kind : {"flyers", "titles", "ingames", "logos"}) ledger_.clear(key.toStdString(), kind);
        zen1::log::info("artwork: " + key.toStdString() + " is \"" + *name + "\" (No-Intro, by CRC)");
    }
    if (changed) {
        QDir().mkpath(dataRoot_ + QStringLiteral("/Metadata"));
        reg.save(artworkRegistryFile().toStdString());
    }
    return true;
}

void Backend::setSelectedSet(const QString& s) {
    if (s == selectedSet_) return;
    selectedSet_ = s;
    auto lib = loadSettings(libraryFile_);
    lib.set("ui.selected", s.toStdString());
    lib.save(libraryFile_.toStdString());
    emit selectedChanged();
    emit settingsChanged();
}

void Backend::useDemoLibrary(bool withCollection) {
    // Fixed data for automated screenshots: real titles and details.
    auto g = [](const char* set, const char* title, const char* year, const char* maker, const char* sys, bool supported,
                int players, const char* joy, QStringList buttons, int rot) {
        QVariantMap m;
        m[QStringLiteral("set")] = QString::fromLatin1(set);
        m[QStringLiteral("title")] = QString::fromUtf8(title);
        m[QStringLiteral("year")] = QString::fromLatin1(year);
        m[QStringLiteral("manufacturer")] = QString::fromUtf8(maker);
        m[QStringLiteral("system")] = QString::fromLatin1(sys);
        m[QStringLiteral("status")] = supported ? QStringLiteral("ready") : QStringLiteral("unsupported");
        m[QStringLiteral("supported")] = supported;
        m[QStringLiteral("players")] = players;
        m[QStringLiteral("joystick")] = QString::fromLatin1(joy);
        m[QStringLiteral("buttonNames")] = buttons;
        m[QStringLiteral("buttons")] = static_cast<int>(buttons.size());
        m[QStringLiteral("rotation")] = rot;
        m[QStringLiteral("format")] = QStringLiteral("ZIP ROM set");
        m[QStringLiteral("artwork")] = QString();
        if (!supported) m[QStringLiteral("reason")] = QStringLiteral("Zen1 does not emulate this yet");
        return QVariant(m);
    };
    const QStringList six = {QStringLiteral("Light Punch"), QStringLiteral("Medium Punch"), QStringLiteral("Heavy Punch"),
                             QStringLiteral("Light Kick"), QStringLiteral("Medium Kick"), QStringLiteral("Heavy Kick")};
    games_ = {g("1941", "1941: Counter Attack", "1990", "Capcom", "Capcom CPS-1", true, 2, "8-way", {QStringLiteral("Shot"), QStringLiteral("Loop")}, 270),
              g("ffight", "Final Fight", "1989", "Capcom", "Capcom CPS-1", true, 2, "8-way", {QStringLiteral("Attack"), QStringLiteral("Jump")}, 0),
              g("ghouls", "Ghouls'n Ghosts", "1988", "Capcom", "Capcom CPS-1", true, 2, "8-way", {QStringLiteral("Fire"), QStringLiteral("Jump")}, 0),
              g("mslug", "Metal Slug", "1996", "Nazca / SNK", "SNK Neo Geo MVS", false, 2, "8-way", {}, 0),
              g("mspacman", "Ms. Pac-Man", "1981", "Midway / General Computer Corporation", "Namco Pac-Man", true, 2, "4-way", {}, 90),
              g("mk2", "Mortal Kombat II", "1993", "Midway", "Midway T-Unit", false, 2, "8-way", {}, 0),
              g("pacman", "Pac-Man", "1980", "Namco (Midway license)", "Namco Pac-Man", true, 2, "4-way", {}, 90),
              g("sf2", "Street Fighter II: The World Warrior", "1991", "Capcom", "Capcom CPS-1", true, 2, "8-way", six, 0),
              g("sf2ce", "Street Fighter II': Champion Edition", "1992", "Capcom", "Capcom CPS-1", true, 2, "8-way", six, 0),
              g("strider", "Strider", "1989", "Capcom", "Capcom CPS-1", true, 2, "8-way", {QStringLiteral("Attack"), QStringLiteral("Jump")}, 0),
              g("tmnt", "Teenage Mutant Ninja Turtles", "1989", "Konami", "Konami TMNT", false, 4, "8-way", {}, 0)};
    selectedSet_ = QStringLiteral("sf2ce");
    collections_.clear();
    if (withCollection) {
        // Screenshot data for collections: four CPS-1 games in one folder.
        collections_ << QStringLiteral("Capcom Collection");
        for (auto& v : games_) {
            QVariantMap m = v.toMap();
            if (QStringList{QStringLiteral("ffight"), QStringLiteral("ghouls"), QStringLiteral("sf2"), QStringLiteral("strider"),
                            QStringLiteral("1941")}.contains(m.value(QStringLiteral("set")).toString()))
                m[QStringLiteral("collection")] = QStringLiteral("Capcom Collection");
            v = m;
        }
        selectedSet_ = QStringLiteral("collection:Capcom Collection");
    }
    emit gamesChanged();
    emit selectedChanged();
    applyArtwork();  // (pictures in the Artwork folder, if any: the navigation test uses them)
}

// ---------------------------------------------------------------- settings

QVariantMap Backend::settings() const {
    const auto s = loadSettings(settingsFile_);
    const auto d = loadSettings(displayFile_);
    QVariantMap m;
    m[QStringLiteral("introEnabled")] = s.getBool("intro.enabled", true);
    m[QStringLiteral("introSeconds")] = static_cast<int>(s.getInt("intro.seconds", 6));
    m[QStringLiteral("introSound")] = s.getBool("intro.sound", true);
    m[QStringLiteral("introSkippable")] = s.getBool("intro.skippable", true);
    m[QStringLiteral("scale")] = QString::fromStdString(d.getString("game.scale", "smart"));
    {
        // The selected game's own picture settings (Configurations/games/<set>.toml).
        const bool tile = selectedSet_.startsWith(QStringLiteral("collection:"));  // a collection has no game settings
        const auto g = loadSettings(tile ? QString() : configsDir_ + QStringLiteral("/games/") + selectedSet_ + QStringLiteral(".toml"));
        m[QStringLiteral("gameScale")] = QString::fromStdString(g.getString("display.scale", "default"));
        m[QStringLiteral("gameBezel")] = QString::fromStdString(g.getString("display.bezel", "default"));
        m[QStringLiteral("gameAnchor")] = QString::fromStdString(g.getString("display.anchor", "default"));
        m[QStringLiteral("gameCrop")] = QString::fromStdString(g.getString("display.crop"));
        m[QStringLiteral("gameJoy")] = QString::fromStdString(g.getString("controls.joystick", "default"));
    }
    {
        // Joystick directions per player (controls.toml): auto, four-way or eight-way.
        const auto j = zen1::input::loadJoystickSettings(controlsFile_.toStdString());
        m[QStringLiteral("joyP1")] = QString::fromUtf8(zen1::input::joystickModeKey(j.mode[0]));
        m[QStringLiteral("joyP2")] = QString::fromUtf8(zen1::input::joystickModeKey(j.mode[1]));
    }
    m[QStringLiteral("bezel")] = QString::fromStdString(d.getString("game.bezel", "black"));
    m[QStringLiteral("anchor")] = QString::fromStdString(d.getString("game.anchor", "auto"));
    m[QStringLiteral("sync")] = QString::fromStdString(d.getString("game.sync", "display"));
    m[QStringLiteral("insertCoin")] = s.getBool("insertcoin.enabled", true);
    m[QStringLiteral("insertCoinSound")] = s.getBool("insertcoin.sound", true);
    m[QStringLiteral("menuSounds")] = s.getBool("sound.menu", true);
    m[QStringLiteral("menuVolume")] = static_cast<int>(s.getInt("sound.menu_volume", 70));
    m[QStringLiteral("artworkDownload")] = s.getBool("artwork.download", true);
    m[QStringLiteral("cardArt")] = QString::fromStdString(s.getString("library.card_art", "boxart"));
    m[QStringLiteral("musicEnabled")] = s.getBool("music.enabled", true);
    m[QStringLiteral("musicVolume")] = static_cast<int>(s.getInt("music.volume", 60));
    m[QStringLiteral("volume")] = volume_;
    return m;
}

void Backend::setSetting(const QString& key, const QVariant& value) {
    if (key == QStringLiteral("audio.volume")) {
        setVolume(value.toInt());
        return;
    }
    if (key == QStringLiteral("joystick.p1") || key == QStringLiteral("joystick.p2")) {
        const bool p2 = key == QStringLiteral("joystick.p2");
        const auto mode = zen1::input::joystickModeFromString(value.toString().toStdString());
        QDir().mkpath(configsDir_);
        zen1::input::saveJoystickMode(controlsFile_.toStdString(), p2 ? 1 : 0, mode);
        emit settingsChanged();
        return;
    }
    if (key == QStringLiteral("pergame.joystick")) {
        // This game's own direction mode; "default" goes back to the player settings.
        if (selectedSet_.isEmpty() || selectedSet_.startsWith(QStringLiteral("collection:"))) return;
        QDir().mkpath(configsDir_ + QStringLiteral("/games"));
        const QString file = configsDir_ + QStringLiteral("/games/") + selectedSet_ + QStringLiteral(".toml");
        if (value.toString() == QStringLiteral("default"))
            zen1::input::saveGameJoystickMode(file.toStdString(), std::nullopt);
        else
            zen1::input::saveGameJoystickMode(file.toStdString(), zen1::input::joystickModeFromString(value.toString().toStdString()));
        emit settingsChanged();
        return;
    }
    if (key.startsWith(QStringLiteral("pergame."))) {
        // Per-game display override for the selected game; "default" removes it.
        if (selectedSet_.isEmpty() || selectedSet_.startsWith(QStringLiteral("collection:"))) return;
        const QString file = configsDir_ + QStringLiteral("/games/") + selectedSet_ + QStringLiteral(".toml");
        QDir().mkpath(configsDir_ + QStringLiteral("/games"));
        auto g = loadSettings(file);
        const std::string k = "display." + key.mid(8).toStdString();
        if (value.toString() == QStringLiteral("default")) g.remove(k);
        else g.set(k, value.toString().toStdString());
        g.save(file.toStdString());
        emit settingsChanged();
        return;
    }
    if (key == QStringLiteral("pergame-reset")) {
        if (selectedSet_.isEmpty() || selectedSet_.startsWith(QStringLiteral("collection:"))) return;
        const QString file = configsDir_ + QStringLiteral("/games/") + selectedSet_ + QStringLiteral(".toml");
        auto g = loadSettings(file);
        for (const char* k : {"display.scale", "display.bezel", "display.anchor", "display.rotate", "display.sync", "display.crop", "display.crop_locked"})
            g.remove(k);
        g.save(file.toStdString());
        emit settingsChanged();
        setMessage(QStringLiteral("Display settings for this game are back to the defaults; Zen1 will learn its picture area again."));
        return;
    }
    const bool displayKey = key.startsWith(QStringLiteral("game."));
    const QString file = displayKey ? displayFile_ : settingsFile_;
    auto s = loadSettings(file);
    const std::string k = key.toStdString();
    switch (value.typeId()) {
    case QMetaType::Bool: s.set(k, value.toBool()); break;
    case QMetaType::Int:
    case QMetaType::LongLong:
    case QMetaType::Double: s.set(k, static_cast<long long>(value.toLongLong())); break;
    default: s.set(k, value.toString().toStdString()); break;
    }
    std::string err;
    if (!s.save(file.toStdString(), &err)) setMessage(QStringLiteral("Could not save setting: ") + QString::fromStdString(err));
    emit settingsChanged();
    if (key.startsWith(QStringLiteral("music."))) updateMusic(250);
    if (key == QStringLiteral("library.card_art")) applyArtwork();
}

void Backend::playIntroSound(double seconds) {
    if (masterGain() <= 0.0f) return;
    if (!introAudio_.play(seconds, masterGain())) zen1::log::warn("intro sound unavailable");
}
void Backend::stopIntroSound() { introAudio_.fadeOut(); }

// Menu events from the panels and the Deck, after the duplicate filter.
void Backend::deliverControl(int player, const QString& name) {
    const bool trace = qEnvironmentVariableIsSet("ZEN1_TRACE_CONTROL");   // CI diagnostics (--test-nav)
    if (engine_ || captureMode_ != CaptureMode::None) {
        if (trace)
            std::fprintf(stderr, "test-nav-diag: P%d %s dropped: %s\n", player + 1, qPrintable(name),
                         engine_ ? "a game is running" : "a button capture is open");
        return;
    }
    const double now = static_cast<double>(gestureClock_.nsecsElapsed()) / 1e9;
    if (!debounce_.accept(player, name.toStdString(), now)) {  // Steam Input mirror of the same press
        if (trace) std::fprintf(stderr, "test-nav-diag: P%d %s dropped: duplicate of a press just seen (mirror filter)\n", player + 1, qPrintable(name));
        return;
    }
    emit control(player, name);
}

void Backend::pickerReset(int choice) { picker_.reset(choice); }

QVariantMap Backend::pickerEvent(int fromPlayer, const QString& name) {
    using K = zen1::input::PickerResult::Kind;
    const double now = static_cast<double>(gestureClock_.nsecsElapsed()) / 1e9;
    const auto r = picker_.handle(fromPlayer, name.toStdString(), now);
    QString kind = QStringLiteral("none");
    if (r.kind == K::Move) kind = QStringLiteral("move");
    else if (r.kind == K::Confirm) kind = QStringLiteral("confirm");
    else if (r.kind == K::Cancel) kind = QStringLiteral("cancel");
    return {{QStringLiteral("kind"), kind}, {QStringLiteral("choice"), r.choice}};
}

void Backend::sfx(const QString& name) {
    const auto st = settings();
    zen1::input::SfxSettings cfg;
    cfg.menuSounds = st.value(QStringLiteral("menuSounds")).toBool();
    cfg.insertCoinSound = st.value(QStringLiteral("insertCoinSound")).toBool();
    cfg.menuVolume = st.value(QStringLiteral("menuVolume")).toInt();
    const float gain = zen1::input::sfxGain(name.toStdString(), cfg, masterGain());
    if (gain <= 0.0f) return;  // muted, or 0 %: Zen1 is silent
    sfx_.play(name.toStdString(), gain);  // queued: returns at once, never waits for the audio device
}

// ---------------------------------------------------------------- engine

void Backend::startEngine(const QStringList& extra, const QString& title, const QString& set) {
    if (engine_) return;
    const QString exe = engineDir_ + QStringLiteral("/zen1-engine");
    if (!QFileInfo(exe).isExecutable()) {
        setMessage(QStringLiteral("Engine not found next to the frontend: ") + exe);
        return;
    }
    stopIntroSound();
    music_.fadeOut(350);
    engine_ = new QProcess(this);
    engine_->setProcessChannelMode(QProcess::SeparateChannels);
    engineError_.clear();
    QProcess* proc = engine_;  // the lambdas use this process, never engine_ (it may be cleared or replaced)
    connect(engine_, &QProcess::readyReadStandardError, this, [this, proc] {
        engineError_ += QString::fromUtf8(proc->readAllStandardError());
        if (engineError_.size() > 200000) engineError_ = engineError_.right(100000);
    });
    connect(engine_, &QProcess::finished, this, [this, proc](int code, QProcess::ExitStatus status) {
        const bool crashed = status == QProcess::CrashExit;
        zen1::log::info("engine finished, code " + std::to_string(code) + (crashed ? " (crashed)" : ""));
        if (!engineError_.trimmed().isEmpty())
            zen1::log::info("engine output:\n" + engineError_.right(6000).toStdString());
        if (crashed) {
            setMessage(QStringLiteral("The engine stopped unexpectedly. You are back in the library."));
        } else if (code == 3) {
            QString e = engineError_.trimmed();
            e.remove(QStringLiteral("zen1-engine: "));
            setMessage(e.isEmpty() ? QStringLiteral("The game could not start.") : e);
        } else if (code != 0) {
            setMessage(QStringLiteral("The engine could not open the screen (code %1). See Logs.").arg(code));
        } else {
            setMessage(QString());
        }
        engineKill_.stop();
        proc->deleteLater();
        if (engine_ == proc) engine_ = nullptr;
        // The engine may have changed the volume (1P / 2P double press).
        volume_ = zen1::input::volumePreset(static_cast<int>(loadSettings(settingsFile_).getInt("audio.volume", volume_)));
        emit volumeChanged();
        for (auto& g : gesture_) g.reset();
        updateMusic(1200);
        if (rescanAfterGame_) {
            rescanAfterGame_ = false;
            rescanTimer_.start();
        }
        runningSet_.clear();
        runningTitle_.clear();
        input_.setPaused(false);  // also re-scans: panels may have been replugged
        emit changed();
        emit gameExited();
    });
    connect(engine_, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;  // other errors end in finished()
        zen1::log::error("engine failed to start: " + proc->errorString().toStdString());
        setMessage(QStringLiteral("The game engine could not be started: %1").arg(proc->errorString()));
        proc->deleteLater();
        if (engine_ == proc) engine_ = nullptr;
        runningSet_.clear();
        runningTitle_.clear();
        input_.setPaused(false);
        updateMusic(1200);
        emit changed();
        emit gameExited();
    });
    QStringList args = extra;
    // Tests only: extra engine options (e.g. "--frames 300 --mute").
    const QString testArgs = qEnvironmentVariable("ZEN1_ENGINE_EXTRA_ARGS");
    if (!testArgs.isEmpty()) args << testArgs.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (server_.isListening()) args << QStringLiteral("--ipc") << server_.fullServerName();
    runningTitle_ = title;
    runningSet_ = set;
    input_.setPaused(true);
    zen1::log::info("starting engine: " + args.join(QLatin1Char(' ')).toStdString());
    engine_->start(exe, args);
    emit changed();
    emit gameStarted();
}

void Backend::launchGame(const QString& set) {
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        if (g.value(QStringLiteral("set")).toString() != set) continue;
        const QString status = g.value(QStringLiteral("status")).toString();
        if (status == QStringLiteral("unsupported")) {
            sfx(QStringLiteral("error"));
            setMessage(QStringLiteral("NOT SUPPORTED: ") + g.value(QStringLiteral("reason")).toString());
            return;
        }
        if (status != QStringLiteral("ready") && !g.value(QStringLiteral("console")).toString().isEmpty()) {
            // A console that needs the user's own BIOS, which is not there yet.
            sfx(QStringLiteral("error"));
            setMessage(QStringLiteral("%1 needs a BIOS file Zen1 never includes. Put your own here: %2")
                           .arg(g.value(QStringLiteral("system")).toString(),
                                g.value(QStringLiteral("missing")).toStringList().join(QStringLiteral(", "))));
            return;
        }
        if (status != QStringLiteral("ready")) {
            sfx(QStringLiteral("error"));
            setMessage(QStringLiteral("%1.zip is incomplete or a different version (current MAME sets are needed). Missing: %2")
                           .arg(set, g.value(QStringLiteral("missing")).toStringList().mid(0, 4).join(QStringLiteral(", "))));
            return;
        }
        setSelectedSet(set);
        QStringList args{QStringLiteral("--game"), set, QStringLiteral("--games-dir"), gamesDir_};
        if (const QString rom = g.value(QStringLiteral("rom")).toString(); !rom.isEmpty()) {
            args << QStringLiteral("--rom") << rom;  // a console cartridge
            startEngine(args, g.value(QStringLiteral("title")).toString(), set);
            return;
        }
        const QString zip = g.value(QStringLiteral("zip")).toString();
        if (!zip.isEmpty() && QFileInfo(zip).completeBaseName().compare(set, Qt::CaseInsensitive) != 0)
            args << QStringLiteral("--zip") << zip;  // a zip identified by its contents
        startEngine(args, g.value(QStringLiteral("title")).toString(), set);
        return;
    }
}

void Backend::launchTestCard() { startEngine({QStringLiteral("--test-card")}, QStringLiteral("Test card"), {}); }

void Backend::onEngineLine(const QString& line) {
    zen1::log::info("engine: " + line.toStdString());
    if (line.startsWith(QStringLiteral("error "))) setMessage(QStringLiteral("Engine: ") + line.mid(6));
    else if (line.startsWith(QStringLiteral("volume "))) {
        volume_ = zen1::input::volumePreset(line.mid(7).toInt());
        emit volumeChanged();
    } else if (line.startsWith(QStringLiteral("exit "))) {
        engineKill_.start(5000);
    }
    else if (line == QStringLiteral("ready")) emit engineReady();
}

void Backend::checkExitHold() {
    // Leave Zen1 Arcade from the library: hold both player buttons for 3 s.
    const bool holding = !engine_ && input_.playerButtonHeld(0) && input_.playerButtonHeld(1);
    double progress = 0.0;
    if (holding) {
        if (!holdClock_.isValid()) holdClock_.start();
        progress = static_cast<double>(holdClock_.elapsed()) / 3000.0;
    } else {
        holdClock_.invalidate();
    }
    if (progress != exitProgress_) {
        exitProgress_ = progress;
        emit exitProgressChanged();
    }
    if (progress >= 1.0) emit quitRequested();
}

// ---------------------------------------------------------------- controls

void Backend::refreshControllers() {
    input_.refresh(controlsFile_);
    emit changed();
}

bool Backend::beginCaptureOn(const std::string& onlyEventPath, const QString& prompt) {
    const auto report = input_.beginCapture(onlyEventPath);
    zen1::log::info("capture: listening to [" + report.listening.join(QStringLiteral(", ")).toStdString() +
                    "], unreadable [" + report.unreadable.join(QStringLiteral(", ")).toStdString() + "], ignored [" +
                    report.ignored.join(QStringLiteral(", ")).toStdString() + "]");
    if (report.listening.isEmpty()) {
        // Nothing to wait for: say why straight away instead of timing out.
        QString why;
        if (!report.unreadable.isEmpty())
            why = QStringLiteral("Zen1 found a controller but may not read it: %1. "
                                 "Check that your user can read /dev/input (SteamOS gives this to game controllers).")
                      .arg(report.unreadable.join(QStringLiteral("; ")));
        else if (!onlyEventPath.empty())
            why = QStringLiteral("The controller assigned to this player is not connected.");
        else
            why = QStringLiteral("No arcade panel or game controller is connected (Zen1 saw: %1). "
                                 "The Steam Deck's own controls and Steam's virtual controllers are not offered as players.")
                      .arg(report.ignored.isEmpty() ? QStringLiteral("nothing") : report.ignored.join(QStringLiteral(", ")));
        input_.endCapture();
        captureMode_ = CaptureMode::None;
        setMessage(why);
        emit captureChanged();
        return false;
    }
    captureBasePrompt_ = prompt;
    capturePrompt_ = prompt + QStringLiteral("\n\nListening to: ") + report.listening.join(QStringLiteral(", "));
    captureTimeout_.start();
    return true;
}

void Backend::startAssign(int player) {
    captureMode_ = CaptureMode::Assign;
    capturePlayer_ = player;
    if (!beginCaptureOn({}, QStringLiteral("PLAYER %1: press any button on the panel or controller for Player %1").arg(player + 1)))
        return;
    emit captureChanged();
}

namespace {
QString bindLabel(const zen1::input::Bind& b) { return QString::fromStdString(b.label()); }
}  // namespace

bool Backend::saveMaps(const std::array<zen1::input::PanelButtonMap, 2>& maps) {
    std::string err;
    if (!zen1::input::saveButtonMaps(controlsFile_.toStdString(), maps, &err)) {
        setMessage(QStringLiteral("Could not save: ") + QString::fromStdString(err));
        return false;
    }
    input_.setButtonMaps(maps);
    emit mappingChanged();
    emit changed();
    return true;
}

void Backend::startRemap(int player) {
    // Quick setup: press the six gameplay buttons and the player button in order.
    const int dev = input_.assignedDevice(player);
    if (dev < 0) {
        setMessage(QStringLiteral("Assign a controller to Player %1 first.").arg(player + 1));
        return;
    }
    const std::string path = input_.devices()[static_cast<size_t>(dev)].eventPath;
    captureMode_ = CaptureMode::Remap;
    capturePlayer_ = player;
    captureStep_ = 0;
    captureButtons_.clear();
    if (!beginCaptureOn(path, QStringLiteral("PLAYER %1: press %2").arg(player + 1).arg(QString::fromLatin1(kStepNames[0]))))
        return;
    capturePrompt_ = QStringLiteral("PLAYER %1: press %2").arg(player + 1).arg(QString::fromLatin1(kStepNames[0]));
    emit captureChanged();
}

void Backend::startBind(int player, const QString& action) {
    const auto a = zen1::input::actionFromKey(action.toStdString());
    if (!a) return;
    const int dev = input_.assignedDevice(player);
    if (dev < 0) {
        setMessage(QStringLiteral("Assign a controller to Player %1 first.").arg(player + 1));
        return;
    }
    const std::string path = input_.devices()[static_cast<size_t>(dev)].eventPath;
    captureMode_ = CaptureMode::Bind;
    capturePlayer_ = player;
    captureAction_ = *a;
    if (!beginCaptureOn(path, QStringLiteral("PLAYER %1").arg(player + 1))) return;
    pendingBind_.clear();
    capturePrompt_ = QStringLiteral("PLAYER %1  %2\nPress the button%3 you want to use.")
                         .arg(player + 1)
                         .arg(QString::fromLatin1(zen1::input::actionLabel(*a)))
                         .arg(zen1::input::isDirection(*a) ? QStringLiteral(" or move the stick") : QString());
    emit captureChanged();
}

// ------------------------------------------------------------------ per-game controls

namespace {
QString cabinetLabel(int c) {
    return QString::fromLatin1(zen1::input::actionLabel(static_cast<zen1::input::Action>(static_cast<int>(zen1::input::Action::B1) + c)));
}

// Qt key -> SDL key name (what the engine looks up with SDL_GetScancodeFromName). "" = not usable.
QString sdlKeyName(int key, const QString& text) {
    static const QMap<int, QString> named = {
        {Qt::Key_Space, QStringLiteral("Space")},       {Qt::Key_Tab, QStringLiteral("Tab")},
        {Qt::Key_Backspace, QStringLiteral("Backspace")}, {Qt::Key_Shift, QStringLiteral("Left Shift")},
        {Qt::Key_Control, QStringLiteral("Left Ctrl")}, {Qt::Key_Alt, QStringLiteral("Left Alt")},
        {Qt::Key_Up, QStringLiteral("Up")},             {Qt::Key_Down, QStringLiteral("Down")},
        {Qt::Key_Left, QStringLiteral("Left")},         {Qt::Key_Right, QStringLiteral("Right")},
        {Qt::Key_Insert, QStringLiteral("Insert")},     {Qt::Key_Delete, QStringLiteral("Delete")},
        {Qt::Key_Home, QStringLiteral("Home")},         {Qt::Key_End, QStringLiteral("End")},
        {Qt::Key_PageUp, QStringLiteral("PageUp")},     {Qt::Key_PageDown, QStringLiteral("PageDown")},
        {Qt::Key_Return, QStringLiteral("Return")},     {Qt::Key_Enter, QStringLiteral("Return")},
        {Qt::Key_Escape, QStringLiteral("Escape")},
    };
    if (named.contains(key)) return named.value(key);
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) return QStringLiteral("F%1").arg(key - Qt::Key_F1 + 1);
    if (key >= Qt::Key_A && key <= Qt::Key_Z) return QString(QChar(key));
    if (key >= Qt::Key_0 && key <= Qt::Key_9) return QString(QChar(key));
    const QString t = text.trimmed();
    if (t.size() == 1 && t.at(0).isPrint()) return t.toUpper();
    return {};
}

const char* const kDirKeys[4] = {"up", "down", "left", "right"};
}  // namespace

void Backend::onCaptured(int deviceIndex, const QString& bindText) {
    const auto* d = input_.captureDevice(deviceIndex);
    if (!d) return;
    virtualHint_.stop();  // a real device spoke
    captureTimeout_.start();
    const auto bind = zen1::input::Bind::parse(bindText.toStdString());
    if (captureMode_ == CaptureMode::Assign) {
        if (bind.kind != zen1::input::Bind::Kind::Button) return;  // a press, not a stick wobble
        auto ids = zen1::input::loadPlayerBindings(controlsFile_.toStdString());
        const auto id = zen1::input::DeviceIdentity::from(*d);
        const int other = 1 - capturePlayer_;
        if (ids[static_cast<size_t>(other)].sameDevice(id)) {
            ids[static_cast<size_t>(other)] = {};  // a panel belongs to one player only
            ids[static_cast<size_t>(other)].none = true;
        }
        ids[static_cast<size_t>(capturePlayer_)] = id;
        std::string err;
        if (!zen1::input::savePlayerBindings(controlsFile_.toStdString(), ids, &err)) {
            finishCapture(QStringLiteral("Could not save: ") + QString::fromStdString(err));
            return;
        }
        finishCapture(QStringLiteral("Player %1 is now %2").arg(capturePlayer_ + 1).arg(QString::fromStdString(d->name)));
    } else if (captureMode_ == CaptureMode::Remap) {
        if (bind.kind != zen1::input::Bind::Kind::Button) return;
        const int buttonIndex = bind.index;
        if (std::find(captureButtons_.begin(), captureButtons_.end(), buttonIndex) != captureButtons_.end()) {
            capturePrompt_ = QStringLiteral("That button is already used. PLAYER %1: press %2")
                                 .arg(capturePlayer_ + 1)
                                 .arg(QString::fromLatin1(kStepNames[captureStep_]));
            emit captureChanged();
            return;
        }
        captureButtons_.push_back(buttonIndex);
        if (++captureStep_ < 7) {
            capturePrompt_ = QStringLiteral("BUTTON %1 detected.\nPLAYER %2: press %3")
                                 .arg(buttonIndex)
                                 .arg(capturePlayer_ + 1)
                                 .arg(QString::fromLatin1(kStepNames[captureStep_]));
            emit captureChanged();
            return;
        }
        auto maps = zen1::input::loadButtonMaps(controlsFile_.toStdString());
        auto& m = maps[static_cast<size_t>(capturePlayer_)];
        for (int i = 0; i < 6; ++i)
            m[static_cast<zen1::input::Action>(static_cast<int>(zen1::input::Action::B1) + i)] =
                zen1::input::Bind::button(captureButtons_[static_cast<size_t>(i)]);
        m[zen1::input::Action::Player] = zen1::input::Bind::button(captureButtons_[6]);
        // A system button that now overlaps a gameplay button is unset.
        for (auto sys : {zen1::input::Action::Coin, zen1::input::Action::Start, zen1::input::Action::VolumeDown,
                         zen1::input::Action::VolumeUp, zen1::input::Action::ExitGame, zen1::input::Action::RestartGame})
            if (!zen1::input::conflicts(m, m[sys], sys).empty()) m[sys] = zen1::input::Bind::none();
        if (saveMaps(maps)) finishCapture(QStringLiteral("Player %1 buttons saved.").arg(capturePlayer_ + 1));
        else finishCapture(QString());
    } else if (captureMode_ == CaptureMode::GameBind) {
        if (bind.empty()) return;
        // Which player's panel, and which of its six buttons is that?
        int player = -1;
        for (int p = 0; p < 2; ++p) {
            const int dev = input_.assignedDevice(p);
            if (dev >= 0 && input_.devices()[static_cast<size_t>(dev)].eventPath == d->eventPath) player = p;
        }
        if (player < 0) {
            capturePrompt_ = captureBasePrompt_ + QStringLiteral("\n\n%1 is not Player 1's or Player 2's controller (assign it under Controls first).")
                                                      .arg(QString::fromStdString(d->name));
            emit captureChanged();
            return;
        }
        const auto& map = input_.buttonMap(player);
        int cab = -1;
        for (int b = 0; b < 6; ++b)
            if (map[static_cast<zen1::input::Action>(static_cast<int>(zen1::input::Action::B1) + b)] == bind) cab = b;
        if (cab < 0) {
            capturePrompt_ = captureBasePrompt_ + QStringLiteral("\n\n%1 is not one of Player %2's six game buttons. Press one of them, a key, or Esc.")
                                                      .arg(bindLabel(bind)).arg(player + 1);
            emit captureChanged();
            return;
        }
        GameCtl g;
        if (!gameCtl(gameBindSet_, g)) return finishCapture(QString());
        const bool dirRow = std::find(std::begin(kDirKeys), std::end(kDirKeys), gameBindAction_.toStdString()) != std::end(kDirKeys);
        if (dirRow) return;  // directions take keys only
        auto c = zen1::input::loadGameControls(g.file);
        const std::string swapped = c.bindButton(gameBindAction_.toStdString(), cab, g.names);
        QString msg = QStringLiteral("%1 is now %2").arg(gameBindAction_.toUpper(), cabinetLabel(cab));
        if (!swapped.empty()) {
            QStringList b;
            for (int x : c.buttonsFor(swapped, g.names)) b << cabinetLabel(x);
            msg += QStringLiteral(".  %1 moved to %2 (swapped)").arg(QString::fromStdString(swapped).toUpper(), b.join(QStringLiteral(" + ")));
        }
        finishCapture(QString());
        saveGameCtl(g, c, msg);
    } else if (captureMode_ == CaptureMode::Bind) {
        if (bind.empty()) return;
        auto maps = zen1::input::loadButtonMaps(controlsFile_.toStdString());
        auto& m = maps[static_cast<size_t>(capturePlayer_)];
        const auto clash = zen1::input::conflicts(m, bind, captureAction_);
        if (!clash.empty() && pendingBind_ != bindText) {
            // Duplicate: ask for confirmation by pressing the same input again.
            QStringList names;
            for (auto c : clash) names << QString::fromLatin1(zen1::input::actionLabel(c));
            pendingBind_ = bindText;
            capturePrompt_ = QStringLiteral("DETECTED: %1\nAlready used for %2.\nPress it again to use it for both, or press a different one.")
                                 .arg(bindLabel(bind), names.join(QStringLiteral(", ")));
            emit captureChanged();
            return;
        }
        m[captureAction_] = bind;
        if (saveMaps(maps))
            finishCapture(QStringLiteral("Player %1  %2 = %3%4")
                              .arg(capturePlayer_ + 1)
                              .arg(QString::fromLatin1(zen1::input::actionLabel(captureAction_)), bindLabel(bind),
                                   clash.empty() ? QString() : QStringLiteral(" (shared)")));
        else finishCapture(QString());
    }
}

void Backend::finishCapture(const QString& msg) {
    captureTimeout_.stop();
    virtualHint_.stop();
    captureMode_ = CaptureMode::None;
    capturePrompt_.clear();
    pendingBind_.clear();
    input_.endCapture();
    if (!msg.isNull()) setMessage(msg);
    emit captureChanged();
    emit changed();
    emit mappingChanged();
}

void Backend::cancelCapture() {
    if (captureMode_ != CaptureMode::None) finishCapture(QStringLiteral("Cancelled (you asked): nothing was changed."));
}

void Backend::clearBind(int player, const QString& action) {
    const auto a = zen1::input::actionFromKey(action.toStdString());
    if (!a) return;
    auto maps = zen1::input::loadButtonMaps(controlsFile_.toStdString());
    maps[static_cast<size_t>(player == 1 ? 1 : 0)][*a] = zen1::input::Bind::none();
    if (saveMaps(maps))
        setMessage(QStringLiteral("Player %1  %2 cleared.").arg(player + 1).arg(QString::fromLatin1(zen1::input::actionLabel(*a))));
}

void Backend::resetMapping(int player) {
    auto maps = zen1::input::loadButtonMaps(controlsFile_.toStdString());
    maps[static_cast<size_t>(player == 1 ? 1 : 0)] = zen1::input::PanelButtonMap{};
    if (saveMaps(maps)) setMessage(QStringLiteral("Player %1 buttons are back to the defaults.").arg(player + 1));
}

void Backend::swapMappings() {
    auto maps = zen1::input::loadButtonMaps(controlsFile_.toStdString());
    std::swap(maps[0], maps[1]);
    if (saveMaps(maps)) setMessage(QStringLiteral("Player 1 and Player 2 button layouts swapped."));
}

QVariantList Backend::mapping(int player) const {
    const auto& m = input_.buttonMap(player);
    QVariantList out;
    for (int i = 0; i < zen1::input::kActionCount; ++i) {
        const auto a = static_cast<zen1::input::Action>(i);
        QVariantMap r;
        r[QStringLiteral("key")] = QString::fromLatin1(zen1::input::actionKey(a));
        r[QStringLiteral("label")] = QString::fromLatin1(zen1::input::actionLabel(a));
        r[QStringLiteral("value")] = bindLabel(m[a]);
        r[QStringLiteral("system")] = zen1::input::isSystem(a);
        QStringList clash;
        for (auto c : zen1::input::conflicts(m, m[a], a)) clash << QString::fromLatin1(zen1::input::actionLabel(c));
        r[QStringLiteral("conflict")] = clash.join(QStringLiteral(", "));
        QString note;
        if (m[a].empty()) {
            if (a == zen1::input::Action::Coin || a == zen1::input::Action::Start) note = QStringLiteral("player button press");
            else if (a == zen1::input::Action::VolumeDown) note = QStringLiteral("1P double press");
            else if (a == zen1::input::Action::VolumeUp) note = QStringLiteral("2P double press");
            else if (a == zen1::input::Action::ExitGame) note = QStringLiteral("hold 1P 5 s");
            else if (a == zen1::input::Action::RestartGame) note = QStringLiteral("hold 2P 5 s");
        } else if (a == zen1::input::Action::ExitGame || a == zen1::input::Action::RestartGame) {
            note = QStringLiteral("hold 1 s");
        }
        r[QStringLiteral("note")] = note;
        out << r;
    }
    return out;
}

void Backend::swapPlayers() {
    auto ids = zen1::input::loadPlayerBindings(controlsFile_.toStdString());
    auto maps = zen1::input::loadButtonMaps(controlsFile_.toStdString());
    if (ids[0].empty() && ids[1].empty() && !input_.assigned(0) && !input_.assigned(1)) {
        setMessage(QStringLiteral("Nothing to swap yet: assign the controllers first."));
        return;
    }
    // Panels found by name are written down first, so the swap sticks.
    const auto& devs = input_.devices();
    for (int p = 0; p < 2; ++p)
        if (ids[static_cast<size_t>(p)].empty() && input_.assignedDevice(p) >= 0)
            ids[static_cast<size_t>(p)] = zen1::input::DeviceIdentity::from(devs[static_cast<size_t>(input_.assignedDevice(p))]);
    std::swap(ids[0], ids[1]);
    for (auto& id : ids)
        if (id.empty()) id.none = true;
    std::swap(maps[0], maps[1]);
    zen1::input::savePlayerBindings(controlsFile_.toStdString(), ids);
    saveMaps(maps);
    refreshControllers();
    setMessage(QStringLiteral("Player 1 and Player 2 swapped."));
}

void Backend::resetControls() {
    zen1::input::savePlayerBindings(controlsFile_.toStdString(), {});
    saveMaps({});
    refreshControllers();
    setMessage(QStringLiteral("Controls reset: panels are found by name again, buttons use the default order."));
}

void Backend::unassign(int player) {
    auto ids = zen1::input::loadPlayerBindings(controlsFile_.toStdString());
    const size_t p = static_cast<size_t>(player == 1 ? 1 : 0);
    ids[p] = {};
    ids[p].none = true;  // stays unassigned, even if the panel's name says "Player N"
    zen1::input::savePlayerBindings(controlsFile_.toStdString(), ids);
    refreshControllers();
    setMessage(QStringLiteral("Player %1 has no controller now.").arg(player + 1));
}

void Backend::assignDevice(int index, int player) {
    const auto devs = zen1::input::scanDevices();
    if (index < 0 || static_cast<size_t>(index) >= devs.size()) return;
    const auto& d = devs[static_cast<size_t>(index)];
    if (!zen1::input::isPlayerCandidate(d)) {
        sfx(QStringLiteral("error"));
        setMessage(QStringLiteral("%1 is the Steam Deck's own controls: it can drive the menus but is never a cabinet player.")
                       .arg(QString::fromStdString(d.name)));
        return;
    }
    auto ids = zen1::input::loadPlayerBindings(controlsFile_.toStdString());
    const auto id = zen1::input::DeviceIdentity::from(d);
    if (player == 2) {
        ids = {id, id};
    } else {
        const size_t p = static_cast<size_t>(player == 1 ? 1 : 0);
        if (ids[1 - p].sameDevice(id)) {
            ids[1 - p] = {};
            ids[1 - p].none = true;
        }
        ids[p] = id;
    }
    std::string err;
    if (!zen1::input::savePlayerBindings(controlsFile_.toStdString(), ids, &err)) {
        setMessage(QStringLiteral("Could not save: ") + QString::fromStdString(err));
        return;
    }
    refreshControllers();
    sfx(QStringLiteral("select"));
    setMessage(player == 2 ? QStringLiteral("%1 now serves both players. Set each player's buttons next.").arg(QString::fromStdString(d.name))
                           : QStringLiteral("Player %1 is now %2").arg(player + 1).arg(QString::fromStdString(d.name)));
}

QVariantList Backend::p1Map() const {
    const auto& m = input_.buttonMap(0);
    QVariantList l;
    for (int i = static_cast<int>(zen1::input::Action::B1); i <= static_cast<int>(zen1::input::Action::Player); ++i) {
        if (i == static_cast<int>(zen1::input::Action::Coin) || i == static_cast<int>(zen1::input::Action::Start)) continue;
        const auto& b = m.bind[static_cast<size_t>(i)];
        l << (b.kind == zen1::input::Bind::Kind::Button ? b.index : -1);
    }
    return l;
}

QVariantList Backend::devices() const {
    // Every controller Linux reports, with what Zen1 makes of it.
    QVariantList out;
    const auto devs = zen1::input::scanDevices();
    const auto a = zen1::input::assignPlayers(devs, zen1::input::loadPlayerBindings(controlsFile_.toStdString()));
    for (size_t i = 0; i < devs.size(); ++i) {
        const auto& d = devs[i];
        const bool candidate = zen1::input::isPlayerCandidate(d);
        const bool deck = (d.valve || d.virtualDevice) && d.kind == zen1::input::DeviceKind::Gamepad;
        if (!candidate && !deck) continue;  // keyboards, mice, power buttons...
        QVariantMap m;
        m[QStringLiteral("index")] = static_cast<int>(i);
        m[QStringLiteral("name")] = QString::fromStdString(d.name);
        m[QStringLiteral("ids")] = QString::fromStdString(zen1::input::hex4(d.vendor) + ":" + zen1::input::hex4(d.product));
        m[QStringLiteral("serial")] = QString::fromStdString(d.uniq);
        m[QStringLiteral("port")] = QString::fromStdString(d.byPath.substr(d.byPath.find_last_of('/') + 1));
        m[QStringLiteral("node")] = QString::fromStdString(d.eventPath);
        m[QStringLiteral("detail")] = QStringLiteral("%1 buttons, %2 axes%3").arg(d.buttonCount).arg(d.axisCount)
                                          .arg(d.hasHat ? QStringLiteral(", hat") : QString());
        int player = 0;
        for (int p = 0; p < 2; ++p)
            if (a.players[static_cast<size_t>(p)].device == i) player |= p + 1;  // 3 = both
        m[QStringLiteral("player")] = player;
        m[QStringLiteral("candidate")] = candidate;
        m[QStringLiteral("note")] = !candidate ? QStringLiteral("Steam Deck controls: menus only, never a cabinet player")
                                    : player == 3 ? QStringLiteral("Player 1 and Player 2 (one board)")
                                    : player ? QStringLiteral("Player %1").arg(player) : QStringLiteral("not assigned");
        out << m;
    }
    return out;
}

// ---------------------------------------------------------------- gestures, volume, music

void Backend::gestureTick() {
    if (engine_ || captureMode_ != CaptureMode::None) {
        for (auto& g : gesture_) g.reset();
        return;
    }
    const double now = static_cast<double>(gestureClock_.nsecsElapsed()) / 1e9;
    bool progressChanged = false;
    for (int p = 0; p < 2; ++p) {
        const auto r = input_.resolved(p);
        const auto g = gesture_[static_cast<size_t>(p)].update(r.player, now);
        using GE = zen1::input::ButtonGesture::Event;
        if (g.event == GE::Single) deliverControl(p, QStringLiteral("player"));
        if (g.event == GE::Double) volumeStep(p == 0 ? -1 : 1);
        if (r.volumeDown && !prevVolumeDown_[static_cast<size_t>(p)]) volumeStep(-1);
        if (r.volumeUp && !prevVolumeUp_[static_cast<size_t>(p)]) volumeStep(1);
        prevVolumeDown_[static_cast<size_t>(p)] = r.volumeDown;
        prevVolumeUp_[static_cast<size_t>(p)] = r.volumeUp;
        if (g.progress != gestureProgress_[static_cast<size_t>(p)]) {
            gestureProgress_[static_cast<size_t>(p)] = g.progress;
            progressChanged = true;
        }
    }
    if (progressChanged) emit gestureChanged();
}

float Backend::masterGain() const { return zen1::input::volumeGain(volume_); }

void Backend::setVolume(int percent) {
    const int v = zen1::input::volumePreset(percent);
    if (v != volume_) {
        volume_ = v;
        auto s = loadSettings(settingsFile_);
        s.set("audio.volume", static_cast<long long>(v));
        s.save(settingsFile_.toStdString());
        zen1::log::info("volume " + std::to_string(v));
        updateMusic(200);
        emit volumeChanged();
        emit settingsChanged();
    }
    emit volumeShown();
    if (v > 0) sfx(QStringLiteral("move"));
}

void Backend::volumeStep(int direction) {
    setVolume(direction < 0 ? zen1::input::volumeDown(volume_) : zen1::input::volumeUp(volume_));
}

void Backend::setMusicScene(bool on) {
    musicScene_ = on;
    updateMusic();
}

void Backend::updateMusic(int fadeMs) {
    const auto s = loadSettings(settingsFile_);
    const float gain = s.getBool("music.enabled", true)
                           ? static_cast<float>(s.getInt("music.volume", 60)) / 100.0f * masterGain()
                           : 0.0f;
    if (engine_ || !musicScene_ || gain <= 0.0f) music_.fadeOut(fadeMs);
    else if (!music_.play(gain * 0.8f, fadeMs)) zen1::log::warn("menu music unavailable");
}

QVariantMap Backend::liveMap(int player) const {
    const auto l = input_.live(player);
    QVariantMap m;
    m[QStringLiteral("connected")] = l.connected;
    m[QStringLiteral("name")] = QString::fromStdString(l.name);
    m[QStringLiteral("dirX")] = l.dirX;
    m[QStringLiteral("dirY")] = l.dirY;
    double x = 0, y = 0;
    zen1::input::calibratedPosition(l.calibration, l.nx, l.ny, x, y);
    m[QStringLiteral("rawX")] = l.nx;
    m[QStringLiteral("rawY")] = l.ny;
    m[QStringLiteral("x")] = x;
    m[QStringLiteral("y")] = y;
    m[QStringLiteral("hasAxes")] = l.hasAxes;
    m[QStringLiteral("hasHat")] = l.hasHat;
    m[QStringLiteral("calibrated")] = l.calibration.calibrated;
    m[QStringLiteral("digital")] = l.calibration.digital;
    m[QStringLiteral("deadzone")] = l.calibration.calibrated && !l.calibration.digital ? l.calibration.deadzone : 0.5;
    QVariantList b;
    for (bool v : l.buttons) b << v;
    m[QStringLiteral("buttons")] = b;
    const auto& map = input_.buttonMap(player);
    QVariantList ml;
    for (int i = 0; i < 6; ++i) {
        const auto& bind = map[static_cast<zen1::input::Action>(static_cast<int>(zen1::input::Action::B1) + i)];
        ml << (bind.kind == zen1::input::Bind::Kind::Button ? bind.index : -1);
    }
    const auto& pb = map[zen1::input::Action::Player];
    ml << (pb.kind == zen1::input::Bind::Kind::Button ? pb.index : -1);
    m[QStringLiteral("map")] = ml;
    m[QStringLiteral("source")] = QString::fromStdString(l.source);
    const auto r = input_.resolved(player);
    QVariantList act;
    for (bool v : r.button) act << v;
    m[QStringLiteral("actions")] = act;
    m[QStringLiteral("playerButton")] = r.player;
    m[QStringLiteral("system")] = QVariantMap{{QStringLiteral("coin"), r.coin}, {QStringLiteral("start"), r.start},
                                              {QStringLiteral("volumeDown"), r.volumeDown}, {QStringLiteral("volumeUp"), r.volumeUp},
                                              {QStringLiteral("exitGame"), r.exitGame}, {QStringLiteral("restartGame"), r.restartGame}};
    QVariantList ax;
    for (double v : l.axes) ax << v;
    m[QStringLiteral("axes")] = ax;
    return m;
}

// ---------------------------------------------------------------- calibration

QVariantMap Backend::calibration() const {
    QVariantMap m;
    m[QStringLiteral("player")] = calPlayer_;
    m[QStringLiteral("step")] = calStep_;
    m[QStringLiteral("seconds")] = calClock_.isValid() ? static_cast<double>(calClock_.elapsed()) / 1000.0 : 0.0;
    m[QStringLiteral("deadzone")] = calResult_.deadzone;
    m[QStringLiteral("digital")] = calResult_.digital;
    m[QStringLiteral("minX")] = calResult_.minX;
    m[QStringLiteral("maxX")] = calResult_.maxX;
    m[QStringLiteral("minY")] = calResult_.minY;
    m[QStringLiteral("maxY")] = calResult_.maxY;
    m[QStringLiteral("centerX")] = calResult_.centerX;
    m[QStringLiteral("centerY")] = calResult_.centerY;
    return m;
}

void Backend::calibrationBegin(int player) {
    const auto l = input_.live(player);
    if (!l.connected) {
        sfx(QStringLiteral("error"));
        setMessage(QStringLiteral("Player %1 has no panel connected to calibrate.").arg(player + 1));
        return;
    }
    calPlayer_ = player;
    calResult_ = l.calibration;
    if (!calResult_.calibrated) calResult_.deadzone = 0.5;
    if (!l.hasAxes) {
        // Hat-only stick: switches report directions directly. Nothing to
        // calibrate; the test step shows every direction.
        calResult_ = {};
        calResult_.calibrated = true;
        calResult_.digital = true;
        calStep_ = QStringLiteral("test");
    } else {
        calStep_ = QStringLiteral("intro");
    }
    input_.setStickSuppressed(player, true);
    emit calibrationChanged();
}

void Backend::calibrationStep() {
    if (calPlayer_ < 0) return;
    if (calStep_ == QStringLiteral("intro")) {
        calStep_ = QStringLiteral("centre");
        calRecorder_.beginCentre();
        calClock_.start();
        calTimer_.start();
    } else if (calStep_ == QStringLiteral("adjust")) {
        calStep_ = QStringLiteral("test");
        input_.setCalibration(calPlayer_, calResult_);
    }
    emit calibrationChanged();
}

void Backend::calibrationTick() {
    if (calPlayer_ < 0) {
        calTimer_.stop();
        return;
    }
    const auto l = input_.live(calPlayer_);
    calRecorder_.add(l.nx, l.ny);
    const double t = static_cast<double>(calClock_.elapsed()) / 1000.0;
    if (calStep_ == QStringLiteral("centre") && t >= 3.0) {
        calStep_ = QStringLiteral("range");
        calRecorder_.beginRange();
        calClock_.start();
    } else if (calStep_ == QStringLiteral("range") && t >= 8.0) {
        calTimer_.stop();
        calResult_ = calRecorder_.result(calResult_.deadzone);
        calStep_ = calResult_.digital ? QStringLiteral("test") : QStringLiteral("adjust");
        input_.setCalibration(calPlayer_, calResult_);
    }
    emit calibrationChanged();
}

void Backend::calibrationDeadzone(int delta) {
    if (calPlayer_ < 0 || calResult_.digital) return;
    calResult_.deadzone = std::clamp(calResult_.deadzone + delta * 0.05, 0.1, 0.85);
    input_.setCalibration(calPlayer_, calResult_);
    emit calibrationChanged();
}

void Backend::calibrationSave() {
    if (calPlayer_ < 0) return;
    const auto l = input_.live(calPlayer_);
    std::string err;
    if (zen1::input::saveCalibration(controlsFile_.toStdString(), l.calibrationKey, calResult_, &err))
        setMessage(calResult_.digital
                       ? QStringLiteral("Player %1: digital stick, no correction needed. Saved.").arg(calPlayer_ + 1)
                       : QStringLiteral("Player %1 joystick calibration saved for this controller.").arg(calPlayer_ + 1));
    else
        setMessage(QStringLiteral("Could not save: ") + QString::fromStdString(err));
    input_.setStickSuppressed(calPlayer_, false);
    calPlayer_ = -1;
    calStep_.clear();
    emit calibrationChanged();
}

void Backend::calibrationCancel() {
    calTimer_.stop();
    if (calPlayer_ >= 0) {
        const auto l = input_.live(calPlayer_);
        input_.setCalibration(calPlayer_, zen1::input::loadCalibration(controlsFile_.toStdString(), l.calibrationKey));
        input_.setStickSuppressed(calPlayer_, false);
    }
    calPlayer_ = -1;
    calStep_.clear();
    emit calibrationChanged();
}

void Backend::calibrationReset(int player) {
    const auto l = input_.live(player);
    if (!l.connected) {
        setMessage(QStringLiteral("Player %1 has no panel connected.").arg(player + 1));
        return;
    }
    zen1::input::resetCalibration(controlsFile_.toStdString(), l.calibrationKey);
    input_.setCalibration(player, {});
    setMessage(QStringLiteral("Player %1 joystick back to default settings.").arg(player + 1));
}


bool Backend::gameCtl(const QString& set, GameCtl& out) const {
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        if (g.value(QStringLiteral("set")).toString() != set) continue;
        out.title = g.value(QStringLiteral("title")).toString();
        out.key = g.value(QStringLiteral("profile")).toString();
        if (out.key.isEmpty()) out.key = set;
        out.names.assign(6, std::string());
        const QStringList names = g.value(QStringLiteral("buttonNames")).toStringList();
        for (int i = 0; i < names.size() && i < 6; ++i) out.names[static_cast<size_t>(i)] = names[i].toStdString();
        out.file = zen1::input::gameControlsFile(configsDir_.toStdString(), out.key.toStdString());
        return !out.file.empty();
    }
    return false;
}

QVariantList Backend::gameControlRows(const QString& set) const {
    QVariantList rows;
    GameCtl g;
    if (!gameCtl(set, g)) return rows;
    const auto c = zen1::input::loadGameControls(g.file);
    auto keyOf = [&](const std::string& a) {
        auto it = c.keys.find(a);
        return it == c.keys.end() ? QString() : QString::fromStdString(it->second).toUpper();
    };
    for (const auto& action : zen1::input::GameControls::actions(g.names)) {
        QStringList b;
        for (int cab : c.buttonsFor(action, g.names)) b << cabinetLabel(cab);
        const std::string slot = zen1::input::slotKey(zen1::input::slotOf(action, g.names));
        QVariantMap r;
        r[QStringLiteral("action")] = QString::fromStdString(action);
        r[QStringLiteral("label")] = QString::fromStdString(action).toUpper();
        r[QStringLiteral("buttons")] = b.isEmpty() ? QStringLiteral("NO BUTTON") : b.join(QStringLiteral(" + "));
        r[QStringLiteral("key")] = keyOf(slot);
        r[QStringLiteral("kind")] = QStringLiteral("button");
        rows << r;
    }
    for (const char* d : kDirKeys) {
        QVariantMap r;
        r[QStringLiteral("action")] = QString::fromLatin1(d);
        r[QStringLiteral("label")] = QString::fromLatin1(d).toUpper();
        r[QStringLiteral("buttons")] = QStringLiteral("STICK");
        r[QStringLiteral("key")] = keyOf(d);
        r[QStringLiteral("kind")] = QStringLiteral("direction");
        rows << r;
    }
    return rows;
}

bool Backend::saveGameCtl(const GameCtl& g, const zen1::input::GameControls& c, const QString& done) {
    std::string err;
    if (!zen1::input::saveGameControls(g.file, c, g.title.toStdString(), &err)) {
        setMessage(QStringLiteral("Could not save: ") + QString::fromStdString(err));
        return false;
    }
    zen1::log::info("controls: saved profile " + g.key.toStdString() + " (" + g.title.toStdString() + ")");
    if (!done.isEmpty()) setMessage(done);
    emit gameControlsChanged();
    return true;
}

void Backend::startGameBind(const QString& set, const QString& action) {
    GameCtl g;
    if (!gameCtl(set, g)) return;
    gameBindSet_ = set;
    gameBindAction_ = action;
    const bool dir = std::find(std::begin(kDirKeys), std::end(kDirKeys), action.toStdString()) != std::end(kDirKeys);
    captureMode_ = CaptureMode::GameBind;
    const auto report = input_.beginCapture();  // every assigned panel and controller; never the Deck's own controls
    capturePrompt_ = QStringLiteral("%1  %2\n").arg(g.title.toUpper(), action.toUpper()) +
                     (dir ? QStringLiteral("Press a keyboard key for this direction (the stick always works too).")
                          : QStringLiteral("Press the cabinet or controller button you want, or a keyboard key.")) +
                     (report.listening.isEmpty() || dir ? QString()
                                                        : QStringLiteral("\n\nListening to: ") + report.listening.join(QStringLiteral(", ")));
    captureBasePrompt_ = capturePrompt_;
    captureTimeout_.start();
    emit captureChanged();
}

void Backend::gameKeyCaptured(int qtKey, const QString& text) {
    if (captureMode_ != CaptureMode::GameBind) return;
    if (qtKey == Qt::Key_Escape) {
        cancelCapture();
        return;
    }
    const QString name = sdlKeyName(qtKey, text);
    if (name.isEmpty()) return;  // a modifier on its own, a dead key...
    if (zen1::input::reservedKey(name.toStdString())) {
        capturePrompt_ = QStringLiteral("%1 is one of Zen1's own keys (Esc, F5, F9, Enter, 1, 2).\nPress another key, or Esc to cancel.").arg(name.toUpper());
        emit captureChanged();
        return;
    }
    GameCtl g;
    if (!gameCtl(gameBindSet_, g)) return finishCapture(QString());
    auto c = zen1::input::loadGameControls(g.file);
    std::string action = gameBindAction_.toStdString();
    const int slot = zen1::input::slotOf(action, g.names);
    if (slot >= 0) action = zen1::input::slotKey(slot);
    const std::string moved = c.bindKey(action, name.toStdString());
    QString msg = QStringLiteral("%1: key %2").arg(gameBindAction_.toUpper(), name.toUpper());
    if (!moved.empty()) msg += QStringLiteral(" (taken from another action)");
    finishCapture(QString());
    saveGameCtl(g, c, msg);
}

void Backend::stepGameButton(const QString& set, const QString& action, int dir) {
    // Without pressing anything (the Steam Deck, or no panel at hand): move the action to the
    // next cabinet button, swapping with whatever was there.
    GameCtl g;
    if (!gameCtl(set, g)) return;
    auto c = zen1::input::loadGameControls(g.file);
    const auto mine = c.buttonsFor(action.toStdString(), g.names);
    if (mine.empty()) {
        c.bindButton(action.toStdString(), 0, g.names);
    } else {
        const int b = mine.front();
        const int to = (b + (dir < 0 ? 5 : 1)) % 6;
        std::swap(c.assign[static_cast<size_t>(b)], c.assign[static_cast<size_t>(to)]);
    }
    saveGameCtl(g, c, QString());
}

void Backend::clearGameKey(const QString& set, const QString& action) {
    GameCtl g;
    if (!gameCtl(set, g)) return;
    auto c = zen1::input::loadGameControls(g.file);
    std::string a = action.toStdString();
    const int slot = zen1::input::slotOf(a, g.names);
    if (slot >= 0) a = zen1::input::slotKey(slot);
    if (!c.keys.count(a)) return;
    c.clearKey(a);
    saveGameCtl(g, c, QStringLiteral("%1: keyboard key removed").arg(action.toUpper()));
}

void Backend::resetGameControls(const QString& set) {
    GameCtl g;
    if (!gameCtl(set, g)) return;
    std::string err;
    if (!zen1::input::resetGameControls(g.file, &err)) {
        setMessage(QStringLiteral("Could not reset: ") + QString::fromStdString(err));
        return;
    }
    setMessage(QStringLiteral("%1: back to its default controls. Other games are unchanged.").arg(g.title));
    emit gameControlsChanged();
}

// ---------------------------------------------------------------- high scores

// The name a game's scores are kept under, from the engine's scan; empty when it has none to reset.
QString Backend::scoreKey(const QString& set) const {
    for (const auto& v : games_) {
        const QVariantMap g = v.toMap();
        if (g.value(QStringLiteral("set")).toString() == set) return g.value(QStringLiteral("scores")).toString();
    }
    return {};
}

bool Backend::hasHighScores(const QString& set) const { return !scoreKey(set).isEmpty(); }

void Backend::resetHighScores(const QString& set) {
    const QString key = scoreKey(set);
    if (engine_ || key.isEmpty()) return;  // never under a running game, which would write them back
    QString title = set;
    for (const auto& v : games_)
        if (v.toMap().value(QStringLiteral("set")).toString() == set) title = v.toMap().value(QStringLiteral("title")).toString();
    const bool ok = zen1::scores::reset(zen1::DataPaths{zen1::defaultDataRoot()}.saves(), key.toStdString());
    zen1::log::info(std::string("high scores: reset ") + key.toStdString() + (ok ? "" : " FAILED"));
    setMessage(ok ? QStringLiteral("%1: high scores reset. Other games and settings are unchanged.").arg(title)
                  : QStringLiteral("Could not reset the high scores of %1.").arg(title));
}

void Backend::resetAllHighScores() {
    if (engine_) return;
    const bool ok = zen1::scores::resetAll(zen1::DataPaths{zen1::defaultDataRoot()}.saves());
    zen1::log::info(std::string("high scores: reset all") + (ok ? "" : " FAILED"));
    setMessage(ok ? QStringLiteral("All high scores have been reset.") : QStringLiteral("Could not reset all high scores."));
}

// ---------------------------------------------------------------- the grid's picture cache

void Backend::setArtCache(ArtCache* c) {
    artCache_ = c;
    if (!c) return;
    c->onBroken = [this](const QString& path) {  // from a loader thread
        QMetaObject::invokeMethod(this, [this, path] { artFileBroken(path); }, Qt::QueuedConnection);
    };
}

QString Backend::thumb(const QString& fileUrl) const {
    // ZEN1_ART_DIRECT=1: the earlier way (Qt's own image cache, file URLs), for the build server's before/after test
    if (!artCache_ || qEnvironmentVariableIsSet("ZEN1_ART_DIRECT") || fileUrl.isEmpty() || !fileUrl.startsWith(QStringLiteral("file:"))) return fileUrl;
    return ArtCache::urlFor(QUrl(fileUrl).toLocalFile());
}

bool Backend::thumbReady(const QString& thumbUrl) const { return artCache_ && artCache_->contains(thumbUrl); }

QVariantMap Backend::artworkStats() const {
    QVariantMap m;
    if (!artCache_) return m;
    const auto s = artCache_->stats();
    m[QStringLiteral("requests")] = static_cast<qulonglong>(s.requests);
    m[QStringLiteral("memoryHits")] = static_cast<qulonglong>(s.memoryHits);
    m[QStringLiteral("diskHits")] = static_cast<qulonglong>(s.diskHits);
    m[QStringLiteral("decodes")] = static_cast<qulonglong>(s.decodes);
    m[QStringLiteral("broken")] = static_cast<qulonglong>(s.broken);
    m[QStringLiteral("megabytes")] = static_cast<double>(s.bytes) / (1024.0 * 1024.0);
    m[QStringLiteral("entries")] = s.entries;
    return m;
}

void Backend::resetArtworkStats() {
    if (artCache_) artCache_->resetStats();
}

// Decode the library's pictures ahead of need on a worker thread (the grid then shows them at once), in grid order,
// until the memory budget is nearly used; the rest are loaded from the thumbnail folder as they come into view.
void Backend::warmThumbnails() {
    if (!artCache_ || qEnvironmentVariableIsSet("ZEN1_ART_DIRECT") || warming_.exchange(true)) return;
    QStringList paths;
    auto add = [&paths](const QVariant& v) {
        const QString u = v.toMap().value(QStringLiteral("artwork")).toString();
        if (u.startsWith(QStringLiteral("file:"))) paths << QUrl(u).toLocalFile();
    };
    for (const auto& v : items_) add(v);     // what the grid shows now (collections' collages too)
    for (const auto& v : games_) add(v);     // then the rest, so a collection opens with its pictures ready
    ArtCache* cache = artCache_;
    QThreadPool::globalInstance()->start([this, cache, paths] {
        cache->warm(paths);
        warming_ = false;
    });
}

void Backend::artFileBroken(const QString& path) {
    // Only what was downloaded: the user's own pictures are never touched.
    if (!path.startsWith(artworkDir_ + QStringLiteral("/downloaded/"))) return;
    const QFileInfo fi(path);
    QString kind = QFileInfo(fi.absolutePath()).fileName();
    if (kind == QStringLiteral("marquees")) kind = QStringLiteral("logos");
    zen1::log::warn("artwork: " + path.toStdString() + " cannot be read: removed, will be fetched again");
    QFile::remove(path);
    goodFiles_.remove(path);
    ledger_.record(fi.completeBaseName().toStdString(), kind.toStdString(), zen1::artwork::Outcome::BadImage, "cache",
                   "the file could not be decoded", QDateTime::currentSecsSinceEpoch());
    ledger_.save(artworkLedgerFile().toStdString());
    artworkApply_.start();
    QTimer::singleShot(3000, this, [this] {
        if (settings().value(QStringLiteral("artworkDownload")).toBool()) startArtworkDownload(false);
    });
}

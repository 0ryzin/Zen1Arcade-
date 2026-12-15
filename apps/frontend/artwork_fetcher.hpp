// SPDX-License-Identifier: GPL-3.0-or-later
//
// Downloads game artwork: one picture at a time through a chain of providers, never giving up the whole run
// because one request failed. Every answer is told apart (found / not there / provider down / no network / TLS /
// timeout / bad image / cannot save) and logged with the provider and the reason; what failed is remembered in the
// ledger so it is looked for again at the right time. Qt Core + Network only (tested without a window).
#pragma once

#include "zen1/artwork_fetch.hpp"

#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <deque>

// URL templates: {kind} {set} {system} {systemLabel} {name}. An empty one switches that provider off.
struct ArtSources {
    QString arcade;        // ArcadeItalia, by MAME set
    QString arcadeThumbs;  // libretro-thumbnails "MAME", by title (second choice for arcade games)
    QString console;       // libretro-thumbnails on raw.githubusercontent.com, by official name
    QString consoleMirror; // thumbnails.libretro.com: the same pictures from another server
    QString dat;           // libretro-database No-Intro DAT, {system}
    QString arcadeNames;   // libretro-database arcade DAT (set -> description), for the "MAME" thumbnails' names
};

// The providers Zen1 uses unless Setup's settings file names others (artwork.source, artwork.console_source,
// artwork.mirror_source, artwork.arcade_thumbs_source, artwork.dat_source).
ArtSources defaultArtSources();

struct ArtJob {
    QString key, set, kind;   // kind: flyers | titles | ingames | logos
    QString title;            // the game's title (arcade second choice, messages)
    QString name;             // consoles: the official (No-Intro) or file name
    QString system;           // libretro-thumbnails repository ("Nintendo_-_Super_Nintendo_Entertainment_System", "MAME")
    bool arcade = false;
    QString savePath;         // where the picture goes
    bool dat = false;         // a No-Intro DAT instead of a picture:
    QString datName, datFile; //   system name for the URL, file to write
    QString datConsole;
};

struct ArtReport {
    int jobs = 0, saved = 0, notFound = 0, providerDown = 0, rateLimited = 0, network = 0, tls = 0, timeout = 0, bad = 0,
        storage = 0, datSaved = 0, requests = 0, stoppedEarly = 0;
    QStringList down;          // providers given up on during this run, with why
    QString lastProblem;       // the last real failure, for the status line
    zen1::artwork::Outcome worst = zen1::artwork::Outcome::Saved;  // the most telling transient failure (Saved = none)
    bool anyProblem() const { return providerDown + rateLimited + network + tls + timeout + bad + storage > 0; }
};
Q_DECLARE_METATYPE(ArtReport)

class ArtworkFetcher : public QObject {
    Q_OBJECT
public:
    ArtworkFetcher(QNetworkAccessManager* net, zen1::artwork::Ledger* ledger, QObject* parent = nullptr);
    void setTimeoutMs(int ms) { timeoutMs_ = ms; }
    void setGapMs(int ms) { gapMs_ = ms; }
    void setUserAgent(const QString& ua) { userAgent_ = ua; }
    bool running() const { return running_; }
    void run(const QList<ArtJob>& jobs, const ArtSources& sources);
    void abort();

    // The words for the Setup screen's status line, from a finished run.
    static QString summary(const ArtReport& r);

signals:
    void status(const QString& text);
    void saved(const QString& key, const QString& kind);  // a picture is in place: show it
    void datSaved(const QString& console);
    void finished(const ArtReport& report);

private:
    struct Attempt {
        QString provider;
        QUrl url;
        int depth = 0;  // symlink hops
    };
    struct JobState {
        bool saved = false;
        int notFound = 0;
        zen1::artwork::Outcome transient = zen1::artwork::Outcome::Saved;
        QString transientProvider, transientDetail, notFoundProviders;
    };
    void nextJob();
    void nextAttempt();
    void endJob();
    void finishRun();
    QList<Attempt> plan(const ArtJob& j) const;
    void handle(QNetworkReply* reply, const Attempt& a);
    void failAttempt(const Attempt& a, zen1::artwork::Outcome o, const QString& detail);
    bool store(const ArtJob& j, const QByteArray& data, const Attempt& a);
    void providerFailed(const QString& provider, zen1::artwork::Outcome o, const QString& detail);
    void providerWorked(const QString& provider) { consecutiveFailures_[provider] = 0; }
    static QString hostOf(const QUrl& u) { return u.host(); }

    QNetworkAccessManager* net_;
    zen1::artwork::Ledger* ledger_;
    QList<ArtJob> jobs_;
    ArtSources src_;
    int index_ = -1;
    std::deque<Attempt> attempts_;
    JobState js_;
    ArtReport report_;
    bool running_ = false;
    int timeoutMs_ = 15000, gapMs_ = 80;
    QString userAgent_ = QStringLiteral("Mozilla/5.0 (X11; Linux x86_64) Zen1Arcade (+https://github.com/0ryzin/Zen1Arcade-)");
    QHash<QString, int> consecutiveFailures_;
    QSet<QString> downProviders_;
    int httpAnswers_ = 0, connectionFailures_ = 0;
    quint64 generation_ = 0;  // a run started after abort() ignores the old run's late answers
};

// SPDX-License-Identifier: GPL-3.0-or-later
//
// The pictures of the game grid, kept: decoded card-size thumbnails live in a memory cache with a byte budget
// (least recently used go first) backed by a disk cache of already-decoded thumbnails, so a picture seen once
// is not decoded from its big original again. QML asks for "image://art/<file>?v=<version>"; a collection being
// opened or closed rebuilds the grid's cards but their pictures come straight back from here (no downloading,
// no decoding). The originals in Artwork/downloaded stay the one source of truth; the thumbnail folder can be
// deleted at any time and is rebuilt.
#pragma once

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QQuickImageProvider>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <list>

class ArtCache : public QQuickImageProvider {
public:
    static constexpr int kWidth = 400;  // what a card needs (the grid is 1280 px wide)
    struct Stats {
        quint64 requests = 0, memoryHits = 0, diskHits = 0, decodes = 0, broken = 0;
        qint64 bytes = 0;
        int entries = 0;
    };

    ArtCache(const QString& thumbDir, qint64 budgetBytes);
    QImage requestImage(const QString& id, QSize* size, const QSize& requestedSize) override;

    // "image://art/..." for a local file (its modified time and size are part of it: a replaced picture is a new one).
    static QString urlFor(const QString& localPath);
    bool contains(const QString& url) const;        // already in memory: loading it is immediate
    void warm(const QStringList& localPaths);        // fill the cache ahead of need (run from a worker thread)
    Stats stats() const;
    void resetStats();

    // Called (from a loader thread) when a file cannot be decoded.
    std::function<void(const QString& path)> onBroken;

private:
    QImage load(const QString& id, bool countRequest);
    QImage fromMemory(const QString& id);
    void insert(const QString& id, const QImage& img);
    static QString pathOf(const QString& id);

    QString thumbDir_;
    qint64 budget_;
    mutable QMutex m_;
    std::list<QString> lru_;  // front = most recently used
    struct Entry {
        QImage img;
        std::list<QString>::iterator at;
    };
    QHash<QString, Entry> map_;
    qint64 bytes_ = 0;
    std::atomic<quint64> requests_{0}, memoryHits_{0}, diskHits_{0}, decodes_{0}, broken_{0};
};

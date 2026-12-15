// SPDX-License-Identifier: GPL-3.0-or-later
#include "art_cache.hpp"

#include "zen1/log.hpp"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMutexLocker>
#include <QUrl>

ArtCache::ArtCache(const QString& thumbDir, qint64 budgetBytes)
    : QQuickImageProvider(QQuickImageProvider::Image), thumbDir_(thumbDir), budget_(budgetBytes) {
    QDir().mkpath(thumbDir_);
}

QString ArtCache::urlFor(const QString& localPath) {
    const QFileInfo fi(localPath);
    // The path travels as base64url (letters, digits, - and _ only): no URL rule can change it on the way.
    return QStringLiteral("image://art/") +
           QString::fromLatin1(localPath.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)) +
           QStringLiteral("?v=") +
           QString::number(fi.lastModified().toMSecsSinceEpoch()) + QLatin1Char('.') + QString::number(fi.size());
}

QString ArtCache::pathOf(const QString& id) {
    // `id` is what follows "image://art/": "<base64url path>?v=<version>"
    const int q = id.indexOf(QLatin1Char('?'));
    const QByteArray b64 = (q < 0 ? id : id.left(q)).toLatin1();
    return QString::fromUtf8(QByteArray::fromBase64(b64, QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

bool ArtCache::contains(const QString& url) const {
    const QString id = url.mid(QStringLiteral("image://art/").size());
    QMutexLocker l(&m_);
    return map_.contains(id);
}

QImage ArtCache::fromMemory(const QString& id) {
    QMutexLocker l(&m_);
    auto it = map_.find(id);
    if (it == map_.end()) return {};
    lru_.splice(lru_.begin(), lru_, it->at);  // most recently used
    return it->img;
}

void ArtCache::insert(const QString& id, const QImage& img) {
    QMutexLocker l(&m_);
    if (map_.contains(id)) return;
    lru_.push_front(id);
    map_.insert(id, Entry{img, lru_.begin()});
    bytes_ += img.sizeInBytes();
    while (bytes_ > budget_ && lru_.size() > 1) {  // the least recently used go; they come back from the disk cache
        const QString old = lru_.back();
        lru_.pop_back();
        bytes_ -= map_.value(old).img.sizeInBytes();
        map_.remove(old);
    }
}

QImage ArtCache::load(const QString& id, bool countRequest) {
    if (countRequest) ++requests_;
    if (QImage m = fromMemory(id); !m.isNull()) {
        if (countRequest) ++memoryHits_;
        return m;
    }
    const QString thumb = thumbDir_ + QLatin1Char('/') +
                          QString::fromLatin1(QCryptographicHash::hash((id + QStringLiteral("|") + QString::number(kWidth)).toUtf8(),
                                                                       QCryptographicHash::Sha1).toHex()) +
                          QStringLiteral(".png");
    QImage img;
    if (QFileInfo::exists(thumb) && img.load(thumb) && !img.isNull()) {
        ++diskHits_;
    } else {
        img = QImage();
        const QString path = pathOf(id);
        QImageReader r(path);
        r.setAutoTransformEnabled(true);
        const QSize sz = r.size();
        if (sz.isValid() && sz.width() > kWidth) r.setScaledSize(QSize(kWidth, qMax(1, sz.height() * kWidth / sz.width())));
        img = r.read();
        ++decodes_;
        if (img.isNull()) {
            ++broken_;
            zen1::log::warn("artwork: cannot decode " + path.toStdString() + ": " + r.errorString().toStdString());
            if (onBroken) onBroken(path);
            return {};
        }
        img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        // Keep the decoded thumbnail (written beside, then renamed: a half file is never read).
        const QString tmp = thumb + QStringLiteral(".tmp");
        if (img.save(tmp, "PNG", 80)) QFile::rename(tmp, thumb);
        else QFile::remove(tmp);
    }
    if (img.format() != QImage::Format_ARGB32_Premultiplied) img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    insert(id, img);
    return img;
}

QImage ArtCache::requestImage(const QString& id, QSize* size, const QSize&) {
    const QImage img = load(id, true);
    if (size) *size = img.size();
    return img;
}

void ArtCache::warm(const QStringList& localPaths) {
    for (const QString& p : localPaths) {
        {
            QMutexLocker l(&m_);
            if (bytes_ > budget_ * 85 / 100) return;  // full enough: the rest comes from the disk cache when needed
        }
        const QString url = urlFor(p);
        const QString id = url.mid(QStringLiteral("image://art/").size());
        if (!QFileInfo::exists(p)) continue;
        load(id, false);
    }
}

ArtCache::Stats ArtCache::stats() const {
    Stats s;
    s.requests = requests_;
    s.memoryHits = memoryHits_;
    s.diskHits = diskHits_;
    s.decodes = decodes_;
    s.broken = broken_;
    QMutexLocker l(&m_);
    s.bytes = bytes_;
    s.entries = static_cast<int>(map_.size());
    return s;
}

void ArtCache::resetStats() {
    requests_ = memoryHits_ = diskHits_ = decodes_ = broken_ = 0;
}

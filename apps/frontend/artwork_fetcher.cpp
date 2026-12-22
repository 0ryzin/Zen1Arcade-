// SPDX-License-Identifier: GPL-3.0-or-later
#include "artwork_fetcher.hpp"

#include "zen1/arcade_art.hpp"

#include "zen1/artwork_id.hpp"
#include "zen1/log.hpp"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QSslError>
#include <QSslSocket>
#include <QTimer>

using zen1::artwork::Outcome;

namespace {
QString libretroKind(const QString& kind) {
    if (kind == QLatin1String("flyers")) return QStringLiteral("Named_Boxarts");
    if (kind == QLatin1String("titles")) return QStringLiteral("Named_Titles");
    if (kind == QLatin1String("ingames")) return QStringLiteral("Named_Snaps");
    return QStringLiteral("Named_Logos");
}
QString arcadeKind(const QString& kind) { return kind == QLatin1String("logos") ? QStringLiteral("marquees") : kind; }
// "Nintendo_-_Super_Nintendo_Entertainment_System" -> "Nintendo - Super Nintendo Entertainment System"
QString systemLabel(QString repo) {
    repo.replace(QStringLiteral("_-_"), QStringLiteral(" - "));
    repo.replace(QLatin1Char('_'), QLatin1Char(' '));
    return repo;
}
QString enc(const QString& s) { return QString::fromLatin1(QUrl::toPercentEncoding(s)); }
std::int64_t nowSecs() { return QDateTime::currentSecsSinceEpoch(); }
const char* qtErrorName(QNetworkReply::NetworkError e) {
    switch (e) {
    case QNetworkReply::ConnectionRefusedError: return "connection refused";
    case QNetworkReply::RemoteHostClosedError: return "connection closed by the server";
    case QNetworkReply::HostNotFoundError: return "host not found (DNS)";
    case QNetworkReply::TimeoutError: return "timed out";
    case QNetworkReply::OperationCanceledError: return "timed out";
    case QNetworkReply::SslHandshakeFailedError: return "TLS handshake failed";
    case QNetworkReply::TemporaryNetworkFailureError: return "temporary network failure";
    case QNetworkReply::NetworkSessionFailedError: return "network session failed";
    case QNetworkReply::ProxyConnectionRefusedError: case QNetworkReply::ProxyConnectionClosedError:
    case QNetworkReply::ProxyNotFoundError: case QNetworkReply::ProxyTimeoutError: return "proxy problem";
    case QNetworkReply::TooManyRedirectsError: return "too many redirects";
    case QNetworkReply::InsecureRedirectError: return "insecure redirect refused";
    case QNetworkReply::ProtocolFailure: return "protocol failure";
    default: return "network error";
    }
}
}  // namespace

ArtSources defaultArtSources() {
    const QString raw = QStringLiteral("https://raw.githubusercontent.com/libretro-thumbnails/{system}/master/{kind}/{name}.png");
    ArtSources s;
    s.arcade = QStringLiteral("https://adb.arcadeitalia.net/media/mame.current/{kind}/{set}.png");
    s.arcadeThumbs = raw;
    s.console = raw;
    s.consoleMirror = QStringLiteral("https://thumbnails.libretro.com/{systemLabel}/{kind}/{name}.png");
    s.dat = QStringLiteral("https://raw.githubusercontent.com/libretro/libretro-database/master/metadat/no-intro/{system}.dat");
    s.arcadeNames = QStringLiteral("https://raw.githubusercontent.com/libretro/libretro-database/master/dat/FBNeo%20-%20Arcade%20Games.dat");
    return s;
}

ArtworkFetcher::ArtworkFetcher(QNetworkAccessManager* net, zen1::artwork::Ledger* ledger, QObject* parent)
    : QObject(parent), net_(net), ledger_(ledger) {}

QList<ArtworkFetcher::Attempt> ArtworkFetcher::plan(const ArtJob& j) const {
    QList<Attempt> out;
    auto add = [&](const QString& provider, QString tmpl, const QString& name) {
        if (tmpl.isEmpty()) return;
        tmpl.replace(QStringLiteral("{kind}"), j.arcade && provider == QLatin1String("arcadeitalia") ? arcadeKind(j.kind) : libretroKind(j.kind))
            .replace(QStringLiteral("{set}"), j.set)
            .replace(QStringLiteral("{system}"), j.system)
            .replace(QStringLiteral("{systemLabel}"), enc(systemLabel(j.system)))
            .replace(QStringLiteral("{name}"), enc(name));
        // {system} is a repository name (no spaces); the label form is already percent-encoded
        Attempt a;
        a.provider = provider;
        a.url = QUrl(tmpl);
        out << a;
    };
    if (j.arcade) {
        // First the file known to show this game (built-in list), then the guesses.
        const auto known = zen1::artwork::arcadeArtFile(j.set.toStdString(), j.kind.toStdString());
        if (!known.empty()) add(QStringLiteral("libretro-thumbnails (MAME)"), src_.arcadeThumbs, QString::fromStdString(known));
        // arcadeitalia's folder names are not libretro's: handled in `add` by the provider name
        QString t = src_.arcade;
        t.replace(QStringLiteral("{kind}"), arcadeKind(j.kind)).replace(QStringLiteral("{set}"), j.set);
        if (!t.isEmpty()) {
            Attempt a;
            a.provider = QStringLiteral("arcadeitalia");
            a.url = QUrl(t);
            out << a;
        }
        if (!j.title.isEmpty()) {
            const QString n = QString::fromStdString(zen1::artwork::thumbnailName(j.title.toStdString()));
            add(QStringLiteral("libretro-thumbnails (MAME)"), src_.arcadeThumbs, n);
        }
        return out;
    }
    const QString exact = QString::fromStdString(zen1::artwork::thumbnailName(j.name.toStdString()));
    add(QStringLiteral("libretro-thumbnails"), src_.console, exact);
    add(QStringLiteral("libretro mirror"), src_.consoleMirror, exact);
    int n = 0;
    for (const auto& v : zen1::artwork::nameVariants(j.name.toStdString())) {
        if (++n > 3) break;
        add(QStringLiteral("libretro-thumbnails"), src_.console,
            QString::fromStdString(zen1::artwork::thumbnailName(v)));
    }
    return out;
}

void ArtworkFetcher::run(const QList<ArtJob>& jobs, const ArtSources& sources) {
    if (running_) return;
    jobs_ = jobs;
    src_ = sources;
    index_ = -1;
    report_ = ArtReport();
    report_.jobs = static_cast<int>(jobs.size());
    consecutiveFailures_.clear();
    downProviders_.clear();
    httpAnswers_ = connectionFailures_ = 0;
    running_ = true;
    ++generation_;
    zen1::log::info(std::string("artwork: starting, ") + std::to_string(jobs.size()) + " pictures to look for; TLS " +
                    (QSslSocket::supportsSsl() ? "available (" : "NOT available (") +
                    QSslSocket::sslLibraryVersionString().toStdString() + ")");
    if (!QSslSocket::supportsSsl())
        zen1::log::warn("artwork: this build cannot make secure (https) connections: " +
                        QSslSocket::sslLibraryBuildVersionString().toStdString() + " could not be loaded");
    QTimer::singleShot(0, this, &ArtworkFetcher::nextJob);
}

void ArtworkFetcher::abort() {
    if (!running_) return;
    ++generation_;
    running_ = false;
    attempts_.clear();
}

void ArtworkFetcher::nextJob() {
    if (!running_) return;
    ++index_;
    if (index_ >= jobs_.size()) return finishRun();
    // Every answer was a connection failure: the network is not there; stop and let the retry timer try again.
    if (connectionFailures_ >= 3 && httpAnswers_ == 0) {
        report_.stoppedEarly = static_cast<int>(jobs_.size()) - index_;
        zen1::log::warn("artwork: no provider could be reached; stopping this run (" + std::to_string(report_.stoppedEarly) +
                        " pictures not tried)");
        return finishRun();
    }
    const ArtJob& j = jobs_[index_];
    js_ = JobState();
    attempts_.clear();
    if (j.dat) {
        QString t = j.datConsole == QLatin1String("arcade") ? src_.arcadeNames : src_.dat;
        t.replace(QStringLiteral("{system}"), enc(j.datName));
        Attempt a;
        a.provider = QStringLiteral("libretro-database");
        a.url = QUrl(t);
        if (!t.isEmpty()) attempts_.push_back(a);
        emit status(j.datConsole == QLatin1String("arcade") ? QStringLiteral("Identifying arcade games (name list)")
                                                             : QStringLiteral("Identifying %1 games (No-Intro list)").arg(j.datName));
    } else {
        for (const auto& a : plan(j)) attempts_.push_back(a);
        emit status(QStringLiteral("Searching for artwork: %1 (%2 of %3)")
                        .arg(j.title.isEmpty() ? j.set : j.title).arg(index_ + 1).arg(jobs_.size()));
    }
    nextAttempt();
}

void ArtworkFetcher::nextAttempt() {
    if (!running_) return;
    while (!attempts_.empty() && downProviders_.contains(attempts_.front().provider)) attempts_.pop_front();
    if (attempts_.empty()) return endJob();
    const Attempt a = attempts_.front();
    attempts_.pop_front();
    QNetworkRequest req(a.url);
    req.setHeader(QNetworkRequest::UserAgentHeader, userAgent_);
    req.setRawHeader("Accept", "image/png,image/*;q=0.9,*/*;q=0.5");
    // Some servers refuse requests that do not say where they come from (hotlink protection).
    req.setRawHeader("Referer", (a.url.scheme() + QStringLiteral("://") + a.url.host() + QStringLiteral("/")).toUtf8());
    req.setTransferTimeout(timeoutMs_);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    ++report_.requests;
    QNetworkReply* reply = net_->get(req);
    const quint64 gen = generation_;
    connect(reply, &QNetworkReply::sslErrors, reply, [reply](const QList<QSslError>& errs) {
        QStringList s;
        for (const auto& e : errs) s << e.errorString();
        reply->setProperty("sslDetail", s.join(QStringLiteral("; ")));
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, a, gen] {
        reply->deleteLater();
        if (gen != generation_ || !running_) return;
        handle(reply, a);
    });
}

void ArtworkFetcher::providerFailed(const QString& provider, Outcome o, const QString& detail) {
    const int n = ++consecutiveFailures_[provider];
    if (n >= 3 && !downProviders_.contains(provider)) {
        downProviders_.insert(provider);
        report_.down << QStringLiteral("%1 (%2)").arg(provider, detail);
        zen1::log::warn("artwork: giving up on " + provider.toStdString() + " for this run after " + std::to_string(n) +
                        " failures in a row: " + detail.toStdString() + " [" + zen1::artwork::outcomeName(o) + "]");
    }
}

void ArtworkFetcher::failAttempt(const Attempt& a, Outcome o, const QString& detail) {
    const std::string line = "artwork: " + a.provider.toStdString() + " " + a.url.toString(QUrl::RemoveQuery).toStdString() +
                             " -> " + zen1::artwork::outcomeName(o) + " (" + detail.toStdString() + ")";
    if (o == Outcome::NotFound) zen1::log::info(line);  // ordinary: the provider has no such picture
    else zen1::log::warn(line);
    switch (o) {
    case Outcome::NotFound:
        ++js_.notFound;
        if (!js_.notFoundProviders.contains(a.provider)) js_.notFoundProviders += (js_.notFoundProviders.isEmpty() ? "" : ", ") + a.provider;
        providerWorked(a.provider);  // it answered properly
        break;
    case Outcome::Network: case Outcome::Timeout: case Outcome::Tls:
        ++connectionFailures_;
        [[fallthrough]];
    default:
        if (o != Outcome::BadImage && o != Outcome::Storage) providerFailed(a.provider, o, detail);
        // The most informative transient failure of this picture (a TLS or provider problem over a plain timeout).
        if (js_.transient == Outcome::Saved || o == Outcome::Tls || o == Outcome::ProviderDown || o == Outcome::BadImage) {
            js_.transient = o;
            js_.transientProvider = a.provider;
            js_.transientDetail = detail;
        }
        report_.lastProblem = QStringLiteral("%1: %2").arg(a.provider, detail);
        break;
    }
}

void ArtworkFetcher::handle(QNetworkReply* reply, const Attempt& a) {
    const ArtJob& j = jobs_[index_];
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray data = reply->readAll();
    Outcome o;
    QString detail;
    if (status > 0) {
        ++httpAnswers_;
        connectionFailures_ = 0;
        o = zen1::artwork::classifyHttp(status);
        detail = QStringLiteral("HTTP %1").arg(status);
        if (o == Outcome::ProviderDown && status == 403) detail += QStringLiteral(" (refused)");
    } else {
        detail = QString::fromLatin1(qtErrorName(reply->error()));
        const QString extra = reply->property("sslDetail").toString();
        if (!extra.isEmpty()) detail += QStringLiteral(": ") + extra;
        else if (reply->error() != QNetworkReply::NoError) detail += QStringLiteral(" - ") + reply->errorString();
        switch (reply->error()) {
        case QNetworkReply::SslHandshakeFailedError: o = Outcome::Tls; break;
        case QNetworkReply::TimeoutError: case QNetworkReply::OperationCanceledError: o = Outcome::Timeout; break;
        case QNetworkReply::ProtocolFailure: case QNetworkReply::TooManyRedirectsError:
        case QNetworkReply::InsecureRedirectError: o = Outcome::ProviderDown; break;
        case QNetworkReply::NoError: o = Outcome::ProviderDown; detail = QStringLiteral("no HTTP status"); break;
        default: o = Outcome::Network; break;
        }
    }
    if (o != Outcome::Saved) {
        failAttempt(a, o, detail);
        return QTimer::singleShot(gapMs_, this, &ArtworkFetcher::nextAttempt);
    }
    // A body. A picture?
    if (j.dat) {
        if (data.contains("game (")) {
            QDir().mkpath(QFileInfo(j.datFile).absolutePath());
            QSaveFile f(j.datFile);
            if (f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit()) {
                ++report_.datSaved;
                providerWorked(a.provider);
                zen1::log::info("artwork: No-Intro list for " + j.datName.toStdString() + " saved (" + std::to_string(data.size()) + " bytes)");
                emit datSaved(j.datConsole);
            } else {
                ++report_.storage;
                zen1::log::warn("artwork: cannot save " + j.datFile.toStdString() + ": " + f.errorString().toStdString());
            }
        } else {
            ++report_.bad;
            zen1::log::warn("artwork: the No-Intro answer for " + j.datName.toStdString() + " is not a game list (file names are used)");
        }
        return endJob();
    }
    if (zen1::artwork::sniffImage(std::string_view(data.constData(), static_cast<size_t>(data.size()))) != zen1::artwork::ImageKind::None) {
        providerWorked(a.provider);
        if (store(j, data, a)) {
            js_.saved = true;
            return endJob();
        }
        return QTimer::singleShot(gapMs_, this, &ArtworkFetcher::nextAttempt);
    }
    if (const auto target = zen1::artwork::symlinkTarget(std::string_view(data.constData(), static_cast<size_t>(data.size())))) {
        if (a.depth >= 3) {
            failAttempt(a, Outcome::BadImage, QStringLiteral("too many symlink hops"));
        } else {
            const QUrl next = reply->url().resolved(QUrl(QString::fromStdString(*target), QUrl::TolerantMode));
            if (next.host() != reply->url().host() || next.scheme() != reply->url().scheme()) {
                failAttempt(a, Outcome::BadImage, QStringLiteral("symlink leaves the provider"));
            } else {
                zen1::log::info("artwork: " + a.provider.toStdString() + " names the real file: " + target->c_str());
                Attempt n = a;
                n.url = next;
                n.depth = a.depth + 1;
                attempts_.push_front(n);
            }
        }
        return QTimer::singleShot(gapMs_, this, &ArtworkFetcher::nextAttempt);
    }
    failAttempt(a, Outcome::BadImage, data.isEmpty() ? QStringLiteral("empty answer") : QStringLiteral("not an image (%1 bytes)").arg(data.size()));
    QTimer::singleShot(gapMs_, this, &ArtworkFetcher::nextAttempt);
}

bool ArtworkFetcher::store(const ArtJob& j, const QByteArray& data, const Attempt& a) {
    // Readable as a picture at all?
    QBuffer buf;
    buf.setData(data);
    buf.open(QIODevice::ReadOnly);
    QImageReader reader(&buf);
    if (!reader.canRead() || reader.size().isEmpty()) {
        failAttempt(a, Outcome::BadImage, QStringLiteral("the picture cannot be read"));
        return false;
    }
    if (!QDir().mkpath(QFileInfo(j.savePath).absolutePath())) {
        failAttempt(a, Outcome::Storage, QStringLiteral("cannot create the Artwork folder"));
        ++report_.storage;
        return false;
    }
    QSaveFile f(j.savePath);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) {
        failAttempt(a, Outcome::Storage, f.errorString());
        ++report_.storage;
        return false;
    }
    zen1::log::info("artwork: " + j.key.toStdString() + "/" + j.kind.toStdString() + " saved from " + a.provider.toStdString() +
                    " (" + std::to_string(data.size()) + " bytes) -> " + j.savePath.toStdString());
    emit saved(j.key, j.kind);
    return true;
}

void ArtworkFetcher::endJob() {
    if (!running_) return;
    const ArtJob& j = jobs_[index_];
    auto bump = [this](Outcome o) {
        switch (o) {
        case Outcome::ProviderDown: ++report_.providerDown; break;
        case Outcome::RateLimited: ++report_.rateLimited; break;
        case Outcome::Network: ++report_.network; break;
        case Outcome::Tls: ++report_.tls; break;
        case Outcome::Timeout: ++report_.timeout; break;
        case Outcome::BadImage: ++report_.bad; break;
        default: break;
        }
        if (report_.worst == Outcome::Saved || o == Outcome::Tls) report_.worst = o;
    };
    if (j.dat) {
        if (js_.transient != Outcome::Saved) bump(js_.transient);  // the list could not be fetched: said in the summary
    } else if (js_.saved) {
        ++report_.saved;
        ledger_->record(j.key.toStdString(), j.kind.toStdString(), Outcome::Saved, "", "", nowSecs());
    } else if (js_.transient != Outcome::Saved) {
        const Outcome o = js_.transient;
        bump(o);
        ledger_->record(j.key.toStdString(), j.kind.toStdString(), o, js_.transientProvider.toStdString(),
                        js_.transientDetail.toStdString(), nowSecs());
    } else if (js_.notFound > 0) {
        ++report_.notFound;
        zen1::log::info("artwork: " + j.key.toStdString() + "/" + j.kind.toStdString() + ": no matching artwork (" +
                        js_.notFoundProviders.toStdString() + " have none)");
        ledger_->record(j.key.toStdString(), j.kind.toStdString(), Outcome::NotFound, js_.notFoundProviders.toStdString(), "no such file", nowSecs());
    } else if (!downProviders_.isEmpty()) {
        // every provider was given up on before this picture was tried: nothing learned, nothing recorded
    }
    QTimer::singleShot(gapMs_, this, &ArtworkFetcher::nextJob);
}

void ArtworkFetcher::finishRun() {
    running_ = false;
    zen1::log::info("artwork: finished: " + std::to_string(report_.saved) + " saved, " + std::to_string(report_.notFound) +
                    " not found, " + std::to_string(report_.providerDown + report_.rateLimited + report_.network + report_.tls +
                                                    report_.timeout + report_.bad + report_.storage) +
                    " failed, " + std::to_string(report_.requests) + " requests");
    emit finished(report_);
}

QString ArtworkFetcher::summary(const ArtReport& r) {
    QStringList parts;
    if (r.saved > 0) parts << QStringLiteral("Downloaded %1 picture%2").arg(r.saved).arg(r.saved == 1 ? "" : "s");
    if (r.notFound > 0) parts << QStringLiteral("no matching artwork found for %1").arg(r.notFound);
    QString problem;
    if (r.tls > 0) problem = QStringLiteral("secure connection failed (TLS) for %1").arg(r.tls);
    else if (r.network > 0 && r.stoppedEarly > 0) problem = QStringLiteral("no connection to the artwork servers");
    else if (r.network > 0) problem = QStringLiteral("network connection failure for %1").arg(r.network);
    else if (r.providerDown > 0 || r.rateLimited > 0 || !r.down.isEmpty())
        problem = QStringLiteral("artwork provider unavailable%1").arg(r.down.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(r.down.first()));
    else if (r.timeout > 0) problem = QStringLiteral("artwork provider did not answer in time");
    else if (r.bad > 0) problem = QStringLiteral("%1 invalid or corrupted image%2 received").arg(r.bad).arg(r.bad == 1 ? "" : "s");
    else if (r.storage > 0) problem = QStringLiteral("could not save artwork (permission or storage)");
    if (!problem.isEmpty()) parts << problem;
    if (parts.isEmpty()) return QStringLiteral("Artwork is up to date.");
    QString s = parts.join(QStringLiteral("; "));
    s[0] = s[0].toUpper();
    if (!problem.isEmpty()) s += QStringLiteral(". Will try again later.");
    else s += QLatin1Char('.');
    return s;
}

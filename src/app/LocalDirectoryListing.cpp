#include "LocalDirectoryListing.h"
#include "PeareApi.h"
#include "common/LocalDirectoryReader.h"

#include <QDir>
#include <QFile>
#include <QScopeGuard>
#include <QMimeDatabase>
#include <QMimeType>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <exception>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#endif

namespace pearegui {
LocalDirectoryListing listLocalDirectory(const QString& path, const std::function<bool()>& cancelled) {
    auto listing = peare::localfiles::readDirectory(path, cancelled);
    LocalDirectoryListing result;
    result.entries = std::move(listing.entries);
    result.error = std::move(listing.error);
    return result;
}

QString fileDisplayType(const QString& name) {
    QString leaf = name;
    leaf.replace(QLatin1Char('\\'), QLatin1Char('/'));
    leaf = leaf.section(QLatin1Char('/'), -1);
    const int dot = leaf.lastIndexOf(QLatin1Char('.'));
    if (dot <= 0 || dot == leaf.size() - 1) return QStringLiteral("File");
    static const QMimeDatabase database;
    const QMimeType mime = database.mimeTypeForFile(name, QMimeDatabase::MatchExtension);
    if (mime.isValid() && !mime.isDefault()) return mime.comment();
    return leaf.mid(dot + 1).toUpper() + QStringLiteral(" file");
}

LocalDirectoryWorker::LocalDirectoryWorker(QString path, QStringList ancestors,
        std::shared_ptr<PreparedLocalDirectory> result, QObject* parent)
    : QThread(parent), path_(std::move(path)), ancestors_(std::move(ancestors)), result_(std::move(result)) {}

void LocalDirectoryWorker::run() {
    try {
        const auto listing = listLocalDirectory(path_, [this] { return isInterruptionRequested(); });
        result_->error = listing.error;
        QStringList canonicalAncestors;
        for (const QString& path : ancestors_) {
            if (isInterruptionRequested()) return;
            const QString canonical = QFileInfo(path).canonicalFilePath();
            if (!canonical.isEmpty()) canonicalAncestors.append(canonical);
        }
        result_->entries.reserve(listing.entries.size());
        for (const QFileInfo& info : listing.entries) {
            if (isInterruptionRequested()) return;
            LocalDirectoryEntry entry;
            entry.path = info.absoluteFilePath();
            entry.name = info.fileName();
            entry.directory = info.isDir();
            entry.link = info.isSymLink();
            entry.size = quint64(info.size());
            peare_container_format format = PEARE_CONTAINER_UNKNOWN;
            if (entry.directory && !entry.link &&
                peare_opener_probe_directory(entry.path.toUtf8().constData(), &format) == PEARE_STATUS_OK)
                entry.container = format != PEARE_CONTAINER_UNKNOWN;
            entry.description = entry.container ? containerName(format) :
                (entry.directory ? QStringLiteral("Folder") : fileDisplayType(entry.name));
            if (entry.directory && !entry.container) {
                const QString canonical = info.canonicalFilePath();
#ifdef Q_OS_WIN
                const auto sensitivity = Qt::CaseInsensitive;
#else
                const auto sensitivity = Qt::CaseSensitive;
#endif
                for (const QString& ancestor : canonicalAncestors)
                    if (!canonical.isEmpty() && canonical.compare(ancestor, sensitivity) == 0) entry.cycle = true;
            }
            result_->entries.append(std::move(entry));
        }
    } catch (const std::exception& error) {
        result_->error = QString::fromLocal8Bit(error.what());
    } catch (...) {
        result_->error = QStringLiteral("Unexpected folder listing failure");
    }
}

}

#include "ExtractionJob.h"
#include <QSet>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSaveFile>
#include <QScopeGuard>
#include <QSet>

#include <exception>
#include <memory>
#include <utility>

bool writeResourceFile(const pearegui::Resource& resource, const QString& path,
                       const ExtractionProgress& progress, QString* error, const ExtractionValidation& validate)
{
    auto fail = [&](const QString& reason) { if (error) *error = reason; return false; };
    peare_status status = PEARE_STATUS_OK;
    const auto context = resource.context(&status);
    size_t validated = 0;
    if (status == PEARE_STATUS_OK) status = resource.read(0, nullptr, 0, &validated);
    if (status != PEARE_STATUS_OK)
        return fail(QStringLiteral("Cannot export %1: %2").arg(path, pearegui::statusText(status)));
    if (progress && !progress(context.identifier, 0, context.dataSize)) return fail(QStringLiteral("Canceled"));
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return fail(QStringLiteral("Cannot write %1: %2").arg(path, file.errorString()));
    QByteArray buffer(1024 * 1024, '\0');
    quint64 offset = 0;
    while (offset < context.dataSize) {
        if (progress && !progress(context.identifier, offset, context.dataSize)) {
            file.cancelWriting();
            return fail(QStringLiteral("Canceled"));
        }
        size_t read = 0;
        const size_t capacity = size_t(qMin<quint64>(quint64(buffer.size()), context.dataSize - offset));
        status = resource.read(offset, buffer.data(), capacity, &read);
        if (status != PEARE_STATUS_OK || !read || read > capacity) {
            file.cancelWriting();
            return fail(QStringLiteral("Cannot read %1 at byte %2: %3")
                .arg(context.identifier, QString::number(offset), status == PEARE_STATUS_OK
                    ? QStringLiteral("Invalid read length") : pearegui::statusText(status)));
        }
        if (file.write(buffer.constData(), qint64(read)) != qint64(read)) {
            file.cancelWriting();
            return fail(QStringLiteral("Cannot write %1 at byte %2: %3")
                .arg(path, QString::number(offset), file.errorString()));
        }
        offset += read;
    }
    if (progress && !progress(context.identifier, offset, context.dataSize)) {
        file.cancelWriting();
        return fail(QStringLiteral("Canceled"));
    }
    QString validationError;
    if (validate && !validate(&validationError)) {
        file.cancelWriting();
        return fail(validationError);
    }
    if (!file.commit()) return fail(QStringLiteral("Cannot commit %1: %2").arg(path, file.errorString()));
    return true;
}

namespace {

struct OpenerDeleter {
    void operator()(peare_opener_handle handle) const { peare_opener_destroy(handle); }
};
using Opener = std::unique_ptr<peare_opener_handle_s, OpenerDeleter>;

bool directoryType(const QString& type)
{
    return type.endsWith(QStringLiteral("_DIR"), Qt::CaseInsensitive) ||
        type.endsWith(QStringLiteral("_FOLDER"), Qt::CaseInsensitive) ||
        type.endsWith(QStringLiteral("_DIRECTORY"), Qt::CaseInsensitive);
}

bool fileType(const QString& type)
{
    return type.endsWith(QStringLiteral("_FILE"), Qt::CaseInsensitive) ||
        type.endsWith(QStringLiteral("_LINK"), Qt::CaseInsensitive);
}

bool linked(const QFileInfo& info) { return info.isSymLink() || info.isJunction(); }

bool sameEntry(const pearegui::ResourceContext& actual, const pearegui::ResourceContext& expected)
{
    return actual.identifier == expected.identifier && actual.type == expected.type &&
        actual.language == expected.language && actual.dataSize == expected.dataSize;
}

class ExtractionJob final {
public:
    ExtractionJob(const ExtractionRequest& request, const ExtractionProgress& progress,
                  const ExtractionConflictResolver& resolveConflict)
        : request_(request), progress_(progress), resolveConflict_(resolveConflict),
          conflict_(request.options.conflict), sources_(request.sources.size()), sourceErrors_(request.sources.size()) {
        for (const QString& path : request.sourceFiles) protectedSources_.insert(pearegui::fileIdentityKey(path));
        protectedSources_.insert(pearegui::fileIdentityKey(request.sourcePath));
    }

    QJsonObject run() {
        try {
            QString reason;
            if (!request_.sourceError.isEmpty()) {
                failure(request_.sourcePath, request_.sourceError);
            } else if (!unchanged(&reason)) {
                failure(request_.sourcePath, reason);
            } else if (request_.recursiveResources && linked(QFileInfo(request_.options.destination))) {
                failure(request_.options.destination, QStringLiteral("The generated export folder is a link"));
            } else if (!QDir().mkpath(request_.options.destination)) {
                failure(request_.options.destination, QStringLiteral("Cannot create destination folder"));
            } else {
                root_ = QFileInfo(request_.options.destination).canonicalFilePath();
                rootIdentity_ = pearegui::fileIdentityKey(root_);
                if (root_.isEmpty()) failure(request_.options.destination, QStringLiteral("Cannot resolve destination folder"));
                else if (request_.enumerateRoot) {
                    QString error;
                    auto* opener = source(0, &error);
                    if (opener) enumerate(opener, request_.sources.front(), {}, 0, 0);
                    else failure(request_.sourcePath, error);
                }
                else for (const auto& node : request_.roots) {
                    if (stopped(node.name)) break;
                    visit(node, node.parents, 0);
                }
            }
            if (!sourceChanged_ && !cancelled_ && !unchanged(&reason)) failure(request_.sourcePath, reason);
        } catch (const std::exception& error) {
            failure(request_.options.destination, QString::fromLocal8Bit(error.what()));
        } catch (...) {
            failure(request_.options.destination, QStringLiteral("Unexpected extraction failure"));
        }
        return QJsonObject{{QStringLiteral("extracted"), extracted_}, {QStringLiteral("skipped"), skipped_},
            {QStringLiteral("failed"), failed_}, {QStringLiteral("cancelled"), cancelled_},
            {QStringLiteral("files"), records_}, {QStringLiteral("destination"), request_.options.destination}};
    }

private:
    bool protectsSource(const QString& path) const { return protectedSources_.contains(pearegui::fileIdentityKey(path)); }
    bool safeTarget(const QString& path, QString* error) const {
        if (root_.isEmpty() || pearegui::fileIdentityKey(root_) != rootIdentity_) {
            *error = QStringLiteral("The destination folder changed during extraction");
            return false;
        }
        const QFileInfo target(path);
        if (linked(target) || target.isDir() || protectsSource(path)) {
            *error = QStringLiteral("Output would replace a directory, link or source archive");
            return false;
        }
        QString directory = target.absolutePath();
        for (;;) {
            const QFileInfo parent(directory);
            if (!parent.isDir() || linked(parent)) {
                *error = QStringLiteral("Unsafe or inaccessible output directory");
                return false;
            }
            if (pearegui::fileIdentityKey(directory) == rootIdentity_) break;
            const QString next = parent.absolutePath();
            if (next == directory) {
                *error = QStringLiteral("Output is outside the destination folder");
                return false;
            }
            directory = next;
        }
        return true;
    }
    bool rememberSources(peare_opener_handle opener, QString* error) {
        size_t count = 0;
        peare_status status = peare_opener_get_source_file_count(opener, &count);
        for (size_t index = 0; status == PEARE_STATUS_OK && index < count; ++index) {
            peare_blob path{};
            status = peare_opener_get_source_file_path(opener, index, &path);
            if (status == PEARE_STATUS_OK)
                protectedSources_.insert(pearegui::fileIdentityKey(QString::fromUtf8(reinterpret_cast<const char*>(path.bytes), int(path.length))));
            peare_blob_free(&path);
        }
        if (status == PEARE_STATUS_OK) return true;
        *error = pearegui::statusText(status);
        return false;
    }
    bool stopped(const QString& name) {
        if (sourceChanged_) return true;
        if (!cancelled_ && progress_ && !progress_(name, 0, 0)) cancelled_ = true;
        return cancelled_;
    }
    bool unchanged(QString* error) {
        const QFileInfo info(request_.sourcePath);
        if (!info.isDir() && info.size() == request_.sourceSize && info.lastModified() == request_.sourceModified) return true;
        sourceChanged_ = true;
        *error = QStringLiteral("The source changed after opening. Reopen it before extraction.");
        return false;
    }
    void record(const QString& path, const QString& status, const QString& error = QString()) {
        QJsonObject row{{QStringLiteral("path"), path}, {QStringLiteral("status"), status}};
        if (!error.isEmpty()) row.insert(QStringLiteral("error"), error);
        records_.append(row);
    }
    void failure(const QString& path, const QString& error) { ++failed_; record(path, QStringLiteral("Failed"), error); }

    peare_status credentials(peare_opener_handle opener, const ExtractionSource& source) {
        QByteArray password = source.password.toUtf8();
        peare_status status = peare_opener_set_password(opener, source.password.isNull() ? nullptr : password.constData());
        password.fill(0);
        if (status == PEARE_STATUS_OK) status = peare_opener_set_tibx_private_key(opener,
            reinterpret_cast<const uint8_t*>(source.privateKey.constData()), size_t(source.privateKey.size()));
        QByteArray passphrase = source.keyPassphrase.toUtf8();
        if (status == PEARE_STATUS_OK) status = peare_opener_set_tibx_key_passphrase(opener,
            source.keyPassphrase.isNull() ? nullptr : passphrase.constData());
        passphrase.fill(0);
        return status;
    }
    Opener openNested(const pearegui::Resource& resource, const ExtractionSource& source, QString* error) {
        if (!source.error.isEmpty()) { *error = source.error; return {}; }
        peare_source_handle nested = nullptr;
        peare_opener_handle handle = nullptr;
        const auto cleanup = qScopeGuard([&] { if (nested) peare_source_destroy(nested); });
        peare_status status = peare_resource_get_source(resource.handle(), &nested);
        if (status == PEARE_STATUS_OK) status = peare_opener_create(&handle);
        Opener child(handle);
        if (status == PEARE_STATUS_OK) status = credentials(handle, source);
        if (status == PEARE_STATUS_OK) status = peare_opener_open(handle, nested);
        if (status != PEARE_STATUS_OK) { *error = pearegui::statusText(status); return {}; }
        if (!rememberSources(handle, error)) return {};
        return child;
    }
    peare_opener_handle source(int id, QString* error) {
        if (id < 0 || size_t(id) >= sources_.size()) { *error = QStringLiteral("Invalid extraction source"); return nullptr; }
        if (sources_[id]) return sources_[id].get();
        if (!sourceErrors_[id].isEmpty()) { *error = sourceErrors_[id]; return nullptr; }
        const auto& definition = request_.sources[id];
        QString reason = definition.error;
        Opener opener;
        if (reason.isEmpty() && definition.parent < 0) {
            if (unchanged(&reason)) {
                peare_opener_handle handle = nullptr;
                peare_status status = peare_opener_create(&handle);
                opener.reset(handle);
                if (status == PEARE_STATUS_OK) status = credentials(handle, definition);
                if (status == PEARE_STATUS_OK) status = peare_opener_open_file(handle, request_.sourcePath.toUtf8().constData());
                if (status != PEARE_STATUS_OK) reason = pearegui::statusText(status);
            }
        } else if (reason.isEmpty()) {
            peare_opener_handle parent = definition.parent < id ? source(definition.parent, &reason) : nullptr;
            if (!parent && reason.isEmpty()) reason = QStringLiteral("Invalid container ancestry");
            if (parent) {
                auto resource = openResource(parent, definition.folder, definition.index, &definition.expected, &reason);
                if (resource.isValid()) opener = openNested(resource, definition, &reason);
            }
        }
        if (!opener) {
            sourceErrors_[id] = reason.isEmpty() ? QStringLiteral("Cannot open extraction source") : reason;
            *error = sourceErrors_[id];
            return nullptr;
        }
        if (!rememberSources(opener.get(), error)) { sourceErrors_[id] = *error; return nullptr; }
        sources_[id] = std::move(opener);
        return sources_[id].get();
    }
    pearegui::Resource openResource(peare_opener_handle opener, size_t folder, size_t index,
                                    const pearegui::ResourceContext* expected, QString* error) {
        peare_resource_handle handle = nullptr;
        peare_status status = peare_opener_open_resource_at(opener, folder, index, &handle);
        pearegui::Resource resource(handle);
        if (status == PEARE_STATUS_OK) {
            const auto context = resource.context(&status);
            if (status == PEARE_STATUS_OK && expected && !sameEntry(context, *expected)) {
                *error = QStringLiteral("The resource changed after selection");
                return {};
            }
        }
        if (status != PEARE_STATUS_OK) { *error = pearegui::statusText(status); return {}; }
        return resource;
    }
    QString folderPath(const QStringList& parts) {
        QString path = root_;
        if (!request_.options.preservePaths) return path;
        for (const auto& part : parts) {
            path = QDir(path).filePath(pearegui::sanitizeFileName(part));
            if (linked(QFileInfo(path)) || !QDir().mkpath(path)) return {};
        }
        return path;
    }
    void write(const pearegui::Resource& resource, const QString& name, const QStringList& parents, bool fileEntry) {
        QString directory = folderPath(parents);
        if (directory.isEmpty()) { failure(name, QStringLiteral("Unsafe or inaccessible output directory")); return; }
        peare_status status = PEARE_STATUS_OK;
        const auto context = resource.context(&status);
        if (status != PEARE_STATUS_OK) { failure(name, pearegui::statusText(status)); return; }
        QString fileName = pearegui::sanitizeFileName(name);
        if (!fileEntry && QFileInfo(context.identifier).suffix().isEmpty())
            fileName += pearegui::originalExtension(context.type, {}, context.identifier);
        QString target = QDir(directory).filePath(fileName);
        const QFileInfo existing(target);
        QString error;
        if (!safeTarget(target, &error)) { failure(target, error); return; }
        if (existing.exists()) {
            auto conflict = conflict_;
            if (conflict == ExtractionOptions::Ask) {
                if (!resolveConflict_) { failure(target, QStringLiteral("Conflict decision is unavailable")); return; }
                ExtractionConflictInfo info;
                info.path = target;
                info.incomingSize = context.dataSize;
                info.existingSize = existing.size();
                info.existingModified = existing.lastModified();
                const auto decision = resolveConflict_(info);
                if (decision.cancelled || stopped(target)) {
                    cancelled_ = true;
                    record(target, QStringLiteral("Cancelled"));
                    return;
                }
                if (!safeTarget(target, &error)) { failure(target, error); return; }
                const QFileInfo current(target);
                if (!current.exists() || current.size() != info.existingSize ||
                    current.lastModified() != info.existingModified) {
                    failure(target, QStringLiteral("The destination file changed while awaiting a decision"));
                    return;
                }
                conflict = decision.conflict;
                if (conflict != ExtractionOptions::KeepBoth && conflict != ExtractionOptions::Skip &&
                    conflict != ExtractionOptions::Replace) {
                    failure(target, QStringLiteral("Invalid conflict decision")); return;
                }
                if (decision.applyToAll) conflict_ = conflict;
            }
            if (conflict == ExtractionOptions::Skip) { ++skipped_; record(target, QStringLiteral("Skipped")); return; }
            if (conflict == ExtractionOptions::KeepBoth) {
                int number = 2;
                do {
                    const QString suffix = existing.completeSuffix();
                    target = existing.dir().filePath(existing.completeBaseName() + QStringLiteral("_%1").arg(number++) +
                        (suffix.isEmpty() ? QString() : QLatin1Char('.') + suffix));
                } while (QFileInfo::exists(target) || linked(QFileInfo(target)));
            }
        }
        if (writeResourceFile(resource, target, progress_, &error, [this, target](QString* reason) {
            return safeTarget(target, reason) && unchanged(reason);
        })) {
            ++extracted_; record(target, QStringLiteral("Extracted"));
        }
        else if (error == QStringLiteral("Canceled")) { cancelled_ = true; record(target, QStringLiteral("Cancelled"), error); }
        else failure(target, error);
    }
    void visit(const ExtractionNode& node, QStringList parents, int depth) {
        if (stopped(node.name)) return;
        if (depth > (request_.recursiveResources ? 32 : 128)) { failure(node.name, QStringLiteral("Export depth limit exceeded")); return; }
        if (!node.error.isEmpty()) { failure(node.name, node.error); return; }
        QString error;
        pearegui::Resource resource;
        pearegui::ResourceContext context;
        if (node.resource) {
            const auto opener = source(node.source, &error);
            if (opener) resource = openResource(opener, node.folder, node.index, &node.expected, &error);
            if (!resource.isValid()) { failure(node.name, error); return; }
            peare_status status = PEARE_STATUS_OK;
            context = resource.context(&status);
            if (status != PEARE_STATUS_OK) { failure(node.name, pearegui::statusText(status)); return; }
        }
        const bool nested = request_.recursiveResources && node.resource &&
            (context.isContainer || !node.children.empty());
        if (!node.directory && !nested) {
            write(resource, node.name, parents, !request_.recursiveResources && node.fileEntry);
            return;
        }
        parents.append(node.name);
        if (folderPath(parents).isEmpty()) { failure(node.name, QStringLiteral("Unsafe or inaccessible output directory")); return; }
        if (!node.children.empty()) {
            for (const auto& child : node.children) { if (stopped(child.name)) break; visit(child, parents, depth + 1); }
        } else if (node.resource && context.isContainer) {
            const int childId = childSource(node.source, node.folder, node.index);
            const auto& credentials = request_.sources[childId < 0 ? node.source : childId];
            auto child = openNested(resource, credentials, &error);
            if (!child) { failure(parents.join(QLatin1Char('/')), error); return; }
            enumerate(child.get(), credentials, parents, depth + 1, childId);
        }
    }
    int childSource(int parent, size_t folder, size_t index) const {
        if (parent < 0) return -1;
        for (size_t id = 0; id < request_.sources.size(); ++id) {
            const auto& candidate = request_.sources[id];
            if (candidate.parent == parent && candidate.folder == folder && candidate.index == index) return int(id);
        }
        return -1;
    }
    void enumerate(peare_opener_handle opener, const ExtractionSource& credentials, const QStringList& parents, int depth, int sourceId) {
        if (depth > (request_.recursiveResources ? 32 : 128)) { failure(parents.join(QLatin1Char('/')), QStringLiteral("Export depth limit exceeded")); return; }
        size_t folders = 0;
        peare_status status = peare_opener_get_folder_count(opener, &folders);
        if (status != PEARE_STATUS_OK) { failure(parents.join(QLatin1Char('/')), pearegui::statusText(status)); return; }
        QStringList folderNames;
        QSet<QString> indexedParents;
        for (size_t folder = 0; folder < folders; ++folder) {
            if (stopped(parents.join(QLatin1Char('/')))) return;
            peare_blob name{};
            status = peare_opener_get_folder_type(opener, folder, &name);
            const QString folderName = pearegui::blobToString(name);
            peare_blob_free(&name);
            if (status != PEARE_STATUS_OK) { failure(parents.join(QLatin1Char('/')), pearegui::statusText(status)); return; }
            folderNames.append(folderName);
            QStringList parts = folderName.split(QChar(0x1f), Qt::SkipEmptyParts);
            while (!parts.isEmpty()) { indexedParents.insert(parts.join(QLatin1Char('/'))); parts.removeLast(); }
        }
        for (int folder = 0; folder < folderNames.size(); ++folder) {
            size_t count = 0;
            status = peare_opener_get_resource_count(opener, size_t(folder), &count);
            if (status != PEARE_STATUS_OK) { failure(parents.join(QLatin1Char('/')), pearegui::statusText(status)); continue; }
            for (size_t index = 0; index < count; ++index) {
                if (stopped(parents.join(QLatin1Char('/')))) return;
                QString error;
                auto resource = openResource(opener, size_t(folder), index, nullptr, &error);
                if (!resource.isValid()) { failure(parents.join(QLatin1Char('/')), error); continue; }
                const auto context = resource.context(&status);
                if (status != PEARE_STATUS_OK) { failure(parents.join(QLatin1Char('/')), pearegui::statusText(status)); continue; }
                QStringList parts = folderNames.at(folder).split(QChar(0x1f), Qt::SkipEmptyParts);
                if (!parts.isEmpty() && parts.last() == context.language &&
                    !(context.containerFormat == PEARE_CONTAINER_PE && parts.first() == QStringLiteral(".rsrc")))
                    parts.removeLast();
                QStringList path = parents;
                path.append(parts);
                QStringList ownPath = parts;
                ownPath.append(context.identifier);
                const bool structuralParent = request_.recursiveResources && !fileType(context.type) &&
                    indexedParents.contains(ownPath.join(QLatin1Char('/')));
                if (directoryType(context.type) || structuralParent) {
                    path.append(context.identifier);
                    if (folderPath(path).isEmpty()) { failure(context.identifier, QStringLiteral("Unsafe or inaccessible output directory")); continue; }
                    if (context.isContainer && !indexedParents.contains(ownPath.join(QLatin1Char('/')))) {
                        const int childId = childSource(sourceId, size_t(folder), index);
                        const auto& childCredentials = childId < 0 ? credentials : request_.sources[childId];
                        auto child = openNested(resource, childCredentials, &error);
                        if (!child) failure(path.join(QLatin1Char('/')), error);
                        else enumerate(child.get(), childCredentials, path, depth + 1, childId);
                    }
                } else if (request_.recursiveResources && context.isContainer) {
                    path.append(context.identifier);
                    const int childId = childSource(sourceId, size_t(folder), index);
                    const auto& childCredentials = childId < 0 ? credentials : request_.sources[childId];
                    auto child = openNested(resource, childCredentials, &error);
                    if (!child) failure(path.join(QLatin1Char('/')), error);
                    else enumerate(child.get(), childCredentials, path, depth + 1, childId);
                } else write(resource, context.identifier, path, !request_.recursiveResources && fileType(context.type));
            }
        }
    }
    const ExtractionRequest& request_;
    const ExtractionProgress& progress_;
    const ExtractionConflictResolver& resolveConflict_;
    ExtractionOptions::Conflict conflict_;
    std::vector<Opener> sources_;
    std::vector<QString> sourceErrors_;
    QSet<QString> protectedSources_;
    QString root_;
    QString rootIdentity_;
    QJsonArray records_;
    int extracted_ = 0, skipped_ = 0, failed_ = 0;
    bool cancelled_ = false;
    bool sourceChanged_ = false;
};

}

QJsonObject runExtraction(const ExtractionRequest& request, const ExtractionProgress& progress,
                         const ExtractionConflictResolver& resolveConflict)
{
    try {
        return ExtractionJob(request, progress, resolveConflict).run();
    } catch (const std::exception& error) {
        return QJsonObject{{QStringLiteral("extracted"), 0}, {QStringLiteral("skipped"), 0},
            {QStringLiteral("failed"), 1}, {QStringLiteral("cancelled"), false},
            {QStringLiteral("destination"), request.options.destination},
            {QStringLiteral("files"), QJsonArray{QJsonObject{{QStringLiteral("path"), request.options.destination},
                {QStringLiteral("status"), QStringLiteral("Failed")}, {QStringLiteral("error"), QString::fromLocal8Bit(error.what())}}}}};
    }
}

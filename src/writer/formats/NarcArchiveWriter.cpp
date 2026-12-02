#include "NarcArchiveWriter.h"

#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSaveFile>
#include <QTextCodec>
#include <QTemporaryFile>
#include <QtGlobal>
#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <vector>

namespace peare {
namespace writer {
namespace {

const quint64 kHeaderSize = 16;
const quint64 kBlockHeaderSize = 8;
const quint32 kMaximumDirectories = 4096;
const quint32 kMaximumFiles = 65535;
const qint64 kChunkSize = 1024 * 1024;

quint16 read16(const char* bytes)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(bytes);
    return quint16(p[0]) | (quint16(p[1]) << 8);
}

quint32 read32(const char* bytes)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(bytes);
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) |
           (quint32(p[3]) << 24);
}

void append16(QByteArray* bytes, quint16 value)
{
    bytes->append(char(value));
    bytes->append(char(value >> 8));
}

void append32(QByteArray* bytes, quint32 value)
{
    bytes->append(char(value));
    bytes->append(char(value >> 8));
    bytes->append(char(value >> 16));
    bytes->append(char(value >> 24));
}

bool readAt(QIODevice* input, qint64 offset, int size, QByteArray* output)
{
    if (!input || !output || offset < 0 || size < 0 ||
        quint64(offset) > quint64(input->size()) ||
        quint64(size) > quint64(input->size()) - quint64(offset) || !input->seek(offset))
        return false;
    *output = input->read(size);
    return output->size() == size;
}

bool writeAll(QIODevice* output, const char* data, qint64 size)
{
    while (size > 0) {
        const qint64 written = output->write(data, size);
        if (written <= 0) return false;
        data += written;
        size -= written;
    }
    return true;
}

bool copyRange(QIODevice* input, QIODevice* output, qint64 offset, quint64 size)
{
    if (!input->seek(offset)) return false;
    std::vector<char> buffer(static_cast<size_t>(kChunkSize), char());
    while (size) {
        const qint64 request = qint64(std::min<quint64>(size, buffer.size()));
        const qint64 count = input->read(buffer.data(), request);
        if (count != request || !writeAll(output, buffer.data(), count)) return false;
        size -= quint64(count);
    }
    return true;
}

struct ParsedDirectory {
    quint32 offset = 0;
    quint16 firstFile = 0;
    quint16 parent = 0;
};

bool validComponent(const QString& component, QByteArray* encoded)
{
    if (component.isEmpty() || component == QLatin1String(".") ||
        component == QLatin1String("..") || component.contains(QChar(0)) ||
        component.contains(QLatin1Char('/')) || component.contains(QLatin1Char('\\')))
        return false;
    QTextCodec* codec = QTextCodec::codecForName("Shift-JIS");
    if (!codec) return false;
    const QByteArray name = codec->fromUnicode(component);
    if (name.isEmpty() || name.size() > 127 || codec->toUnicode(name) != component ||
        name.contains('\0')) return false;
    if (encoded) *encoded = name;
    return true;
}

bool normalizePath(const QByteArray& raw, bool directory, QString* path)
{
    if (raw.isEmpty() || !path || raw.contains('\0')) return false;
    QString value = QString::fromUtf8(raw.constData(), raw.size());
    if (value.toUtf8() != raw || value.startsWith(QLatin1Char('/')) ||
        value.startsWith(QLatin1Char('\\')) || value.contains(QLatin1Char('\\')) ||
        (value.size() >= 2 && value.at(1) == QLatin1Char(':'))) return false;
    if (directory) while (value.endsWith(QLatin1Char('/'))) value.chop(1);
    if (value.isEmpty()) return false;
    const QStringList components = value.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    if (components.isEmpty()) return false;
    for (const QString& component : components)
        if (!validComponent(component, nullptr)) return false;
    *path = components.join(QLatin1Char('/'));
    return true;
}

bool decodeFilenameTable(const QByteArray& body, quint32 fileCount,
                         std::map<quint32, QString>* files,
                         std::set<QString>* directories, QString* error)
{
    if (!files || !directories || !error) return false;
    files->clear();
    directories->clear();
    if (body.size() <= 8) return true;
    const quint32 count = read16(body.constData() + 6);
    if (!count || count > kMaximumDirectories || quint64(count) * 8 > quint64(body.size())) {
        *error = QStringLiteral("Invalid NARC filename directory table.");
        return false;
    }
    std::set<quint32> visited;
    std::function<bool(quint32, const QString&)> visit =
        [&](quint32 index, const QString& prefix) -> bool {
            if (index >= count || !visited.insert(index).second) {
                *error = QStringLiteral("Invalid NARC directory reference.");
                return false;
            }
            const char* record = body.constData() + quint64(index) * 8;
            quint32 cursor = read32(record);
            quint32 fileId = read16(record + 4);
            if (cursor < count * 8 || cursor >= quint32(body.size())) {
                *error = QStringLiteral("Invalid NARC filename subtable offset.");
                return false;
            }
            bool terminated = false;
            while (cursor < quint32(body.size())) {
                const quint8 flags = quint8(body.at(int(cursor++)));
                if (!flags) {
                    terminated = true;
                    break;
                }
                const bool isDirectory = (flags & 0x80) != 0;
                const quint8 length = flags & 0x7f;
                if (!length || length > quint32(body.size()) - cursor) {
                    *error = QStringLiteral("Invalid NARC filename entry.");
                    return false;
                }
                const QByteArray encoded = body.mid(int(cursor), length);
                cursor += length;
                QTextCodec* codec = QTextCodec::codecForName("Shift-JIS");
                const QString name = codec ? codec->toUnicode(encoded)
                                           : QString::fromLatin1(encoded);
                QByteArray roundTrip;
                if (!validComponent(name, &roundTrip) || roundTrip != encoded) {
                    *error = QStringLiteral("Invalid NARC filename encoding.");
                    return false;
                }
                const QString fullPath = prefix.isEmpty() ? name
                    : prefix + QLatin1Char('/') + name;
                if (isDirectory) {
                    if (quint32(body.size()) - cursor < 2) {
                        *error = QStringLiteral("Truncated NARC directory reference.");
                        return false;
                    }
                    const quint32 childId = read16(body.constData() + cursor);
                    cursor += 2;
                    if (childId < 0xf000 || childId - 0xf000 >= count) {
                        *error = QStringLiteral("Invalid NARC child directory ID.");
                        return false;
                    }
                    directories->insert(fullPath);
                    if (!visit(childId - 0xf000, fullPath)) return false;
                } else {
                    if (fileId >= fileCount || files->count(fileId)) {
                        *error = QStringLiteral("Invalid or duplicate NARC file ID.");
                        return false;
                    }
                    files->insert(std::make_pair(fileId, fullPath));
                    ++fileId;
                }
            }
            if (!terminated) {
                *error = QStringLiteral("Unterminated NARC filename subtable.");
                return false;
            }
            return true;
        };
    if (!visit(0, QString()) || visited.size() != count) {
        if (error->isEmpty()) *error = QStringLiteral("Unreachable NARC filename directory.");
        return false;
    }
    return true;
}

struct TreeNode {
    QString name;
    bool directory = false;
    int entryIndex = -1;
    std::map<QString, std::unique_ptr<TreeNode> > children;
    quint16 directoryId = 0;
    quint16 firstFileId = 0;
    quint32 subtableOffset = 0;
};

} // namespace

NarcArchiveWriter::NarcArchiveWriter() = default;
NarcArchiveWriter::~NarcArchiveWriter() { abort(); }

void NarcArchiveWriter::abort()
{
    stage_.reset();
    entries_.clear();
    path_.clear();
    active_ = false;
    updating_ = false;
    dirty_ = false;
    alternateBeginning_ = false;
}

bool NarcArchiveWriter::beginCreate(const QString& path, bool alternateBeginning,
                                    QString* error)
{
    abort();
    stage_.reset(new (std::nothrow) QTemporaryFile);
    if (!stage_ || !stage_->open()) {
        if (error) *error = stage_ ? stage_->errorString()
                                   : QStringLiteral("Could not allocate NARC staging.");
        abort();
        return false;
    }
    path_ = path;
    alternateBeginning_ = alternateBeginning;
    active_ = true;
    dirty_ = true;
    return true;
}

bool NarcArchiveWriter::beginUpdate(const QString& path, QString* error)
{
    abort();
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) {
        if (error) *error = input.errorString();
        return false;
    }
    if (!load(&input, error)) {
        abort();
        return false;
    }
    path_ = path;
    active_ = true;
    updating_ = true;
    dirty_ = false;
    return true;
}

bool NarcArchiveWriter::load(QIODevice* input, QString* error)
{
    QByteArray header;
    if (!readAt(input, 0, 16, &header) || header.left(4) != QByteArrayLiteral("NARC")) {
        if (error) *error = QStringLiteral("Invalid NARC header.");
        return false;
    }
    const bool littleBeginning = quint8(header.at(4)) == 0xff &&
        quint8(header.at(5)) == 0xfe && read16(header.constData() + 6) == 1;
    alternateBeginning_ = quint8(header.at(4)) == 0xfe &&
        quint8(header.at(5)) == 0xff && read16(header.constData() + 6) == 0x0100;
    if ((!littleBeginning && !alternateBeginning_) || read32(header.constData() + 8) > quint64(input->size()) ||
        read16(header.constData() + 12) != 16 || read16(header.constData() + 14) != 3) {
        if (error) *error = QStringLiteral("Unsupported NARC header variant.");
        return false;
    }
    Q_UNUSED(littleBeginning);
    const quint32 fileSize = read32(header.constData() + 8);
    quint64 cursor = 16;
    QByteArray section;
    if (!readAt(input, qint64(cursor), 8, &section) || section.left(4) != QByteArrayLiteral("BTAF")) {
        if (error) *error = QStringLiteral("Invalid NARC BTAF block.");
        return false;
    }
    const quint32 fatSize = read32(section.constData() + 4);
    if (fatSize < 12 || fatSize > quint32(std::numeric_limits<int>::max()) ||
        !readAt(input, qint64(cursor), int(fatSize), &section) ||
        quint64(cursor) + fatSize > fileSize) {
        if (error) *error = QStringLiteral("Invalid NARC BTAF dimensions.");
        return false;
    }
    const quint32 fileCount = read16(section.constData() + 8);
    if (read16(section.constData() + 10) != 0 || fileCount > kMaximumFiles ||
        fatSize != 12 + fileCount * 8) {
        if (error) *error = QStringLiteral("Invalid NARC file count.");
        return false;
    }
    const QByteArray fat = section;
    cursor += fatSize;
    if (!readAt(input, qint64(cursor), 8, &section) || section.left(4) != QByteArrayLiteral("BTNF")) {
        if (error) *error = QStringLiteral("Invalid NARC BTNF block.");
        return false;
    }
    const quint32 fntSize = read32(section.constData() + 4);
    if (fntSize < 8 || fntSize > quint32(std::numeric_limits<int>::max()) ||
        quint64(cursor) + fntSize > fileSize ||
        !readAt(input, qint64(cursor), int(fntSize), &section)) {
        if (error) *error = QStringLiteral("Invalid NARC BTNF dimensions.");
        return false;
    }
    const QByteArray fnt = section.mid(8);
    cursor += fntSize;
    if (!readAt(input, qint64(cursor), 8, &section) || section.left(4) != QByteArrayLiteral("GMIF")) {
        if (error) *error = QStringLiteral("Invalid NARC GMIF block.");
        return false;
    }
    const quint32 fimgSize = read32(section.constData() + 4);
    if (fimgSize < 8 || quint64(cursor) + fimgSize != fileSize) {
        if (error) *error = QStringLiteral("Invalid NARC GMIF dimensions.");
        return false;
    }
    const quint64 dataSize = fimgSize - 8;
    std::map<quint32, QString> names;
    std::set<QString> directories;
    QString nameError;
    if (!decodeFilenameTable(fnt, fileCount, &names, &directories, &nameError)) {
        if (error) *error = nameError;
        return false;
    }
    stage_.reset(new (std::nothrow) QTemporaryFile);
    if (!stage_ || !stage_->open()) {
        if (error) *error = stage_ ? stage_->errorString()
                                   : QStringLiteral("Could not allocate NARC staging.");
        return false;
    }
    const quint64 dataOffset = cursor + 8;
    entries_.clear();
    for (quint32 id = 0; id < fileCount; ++id) {
        const char* record = fat.constData() + 12 + id * 8;
        const quint32 start = read32(record);
        const quint32 end = read32(record + 4);
        if (start > end || end > dataSize) {
            if (error) *error = QStringLiteral("NARC file data range is invalid.");
            return false;
        }
        QString name = names.count(id) ? names.find(id)->second
                                       : QStringLiteral("file_%1").arg(id, 4, 10, QLatin1Char('0'));
        const QByteArray utf8 = name.toUtf8();
        Entry entry;
        entry.path = utf8;
        entry.size = end - start;
        entry.dataOffset = stage_->size();
        if (entry.size && !copyRange(input, stage_.get(), qint64(dataOffset + start), entry.size)) {
            if (error) *error = QStringLiteral("Could not stage a NARC file payload.");
            return false;
        }
        entries_.push_back(std::move(entry));
    }
    for (const QString& directory : directories) {
        Entry entry;
        entry.path = directory.toUtf8();
        entry.directory = true;
        entries_.push_back(std::move(entry));
    }
    return true;
}

bool NarcArchiveWriter::validPath(const QByteArray& raw, bool directory, QString* error) const
{
    QString normalized;
    if (!normalizePath(raw, directory, &normalized)) {
        if (error) *error = QStringLiteral("The NARC path is invalid or unsafe.");
        return false;
    }
    for (const QString& component : normalized.split(QLatin1Char('/'))) {
        if (!validComponent(component, nullptr)) {
            if (error) *error = QStringLiteral("The NARC path cannot be encoded as Shift-JIS.");
            return false;
        }
    }
    return true;
}

bool NarcArchiveWriter::pathAvailable(const QByteArray& path, bool directory, int exceptIndex,
                                      QString* error) const
{
    const QString candidate = QString::fromUtf8(path);
    const QString prefix = candidate + QLatin1Char('/');
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (int(i) == exceptIndex) continue;
        const Entry& entry = entries_[i];
        const QString existing = QString::fromUtf8(entry.path);
        if (existing == candidate) {
            if (error) *error = QStringLiteral("A NARC entry with this path already exists.");
            return false;
        }
        if ((!entry.directory && candidate.startsWith(existing + QLatin1Char('/'))) ||
            (!directory && existing.startsWith(prefix))) {
            if (error) *error = QStringLiteral("The NARC path conflicts with a file or directory.");
            return false;
        }
    }
    return true;
}

bool NarcArchiveWriter::appendSource(const QString& sourcePath, QByteArray* data,
                                     quint64* size, QString* error)
{
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly) || source.size() < 0) {
        if (error) *error = source.errorString();
        return false;
    }
    const qint64 offset = stage_->size();
    if (!stage_->seek(offset)) {
        if (error) *error = stage_->errorString();
        return false;
    }
    std::vector<char> buffer(static_cast<size_t>(kChunkSize), char());
    quint64 copied = 0;
    while (true) {
        const qint64 count = source.read(buffer.data(), qint64(buffer.size()));
        if (count < 0 || (count && !writeAll(stage_.get(), buffer.data(), count))) {
            if (error) *error = source.errorString().isEmpty()
                ? stage_->errorString() : source.errorString();
            return false;
        }
        if (!count) break;
        copied += quint64(count);
    }
    if (copied != quint64(source.size())) {
        if (error) *error = QStringLiteral("The source file changed while being read.");
        return false;
    }
    *data = QByteArray::number(offset);
    *size = copied;
    return true;
}

bool NarcArchiveWriter::addDirectory(const QByteArray& rawPath, QString* error)
{
    if (!active_ || !validPath(rawPath, true, error)) return false;
    QString path;
    normalizePath(rawPath, true, &path);
    const QByteArray normalized = path.toUtf8();
    for (const Entry& entry : entries_)
        if (entry.directory && entry.path == normalized) return true;
    if (!pathAvailable(normalized, true, -1, error)) return false;
    Entry entry;
    entry.path = normalized;
    entry.directory = true;
    entries_.push_back(std::move(entry));
    dirty_ = true;
    return true;
}

bool NarcArchiveWriter::addFile(const QString& sourcePath, const QByteArray& rawPath,
                                QString* error)
{
    if (!active_ || !validPath(rawPath, false, error)) return false;
    QString path;
    normalizePath(rawPath, false, &path);
    const QByteArray normalized = path.toUtf8();
    if (!pathAvailable(normalized, false, -1, error)) return false;
    QByteArray offsetBytes;
    quint64 size = 0;
    if (!appendSource(sourcePath, &offsetBytes, &size, error)) return false;
    Entry entry;
    entry.path = normalized;
    entry.dataOffset = offsetBytes.toLongLong();
    entry.size = size;
    entries_.push_back(std::move(entry));
    dirty_ = true;
    QString parent = path.section(QLatin1Char('/'), 0, -2);
    while (!parent.isEmpty()) {
        bool exists = false;
        for (const Entry& current : entries_)
            exists = exists || (current.directory && QString::fromUtf8(current.path) == parent);
        if (!exists) {
            Entry directory;
            directory.path = parent.toUtf8();
            directory.directory = true;
            entries_.push_back(std::move(directory));
        }
        parent = parent.section(QLatin1Char('/'), 0, -2);
    }
    return true;
}

bool NarcArchiveWriter::replaceFile(const QString& sourcePath, const QByteArray& rawPath,
                                    QString* error)
{
    if (!active_ || !validPath(rawPath, false, error)) return false;
    QString path;
    normalizePath(rawPath, false, &path);
    int index = -1;
    for (size_t i = 0; i < entries_.size(); ++i)
        if (!entries_[i].directory && entries_[i].path == path.toUtf8()) index = int(i);
    if (index < 0) {
        if (error) *error = QStringLiteral("The NARC file to replace was not found.");
        return false;
    }
    QByteArray offsetBytes;
    quint64 size = 0;
    if (!appendSource(sourcePath, &offsetBytes, &size, error)) return false;
    entries_[size_t(index)].dataOffset = offsetBytes.toLongLong();
    entries_[size_t(index)].size = size;
    dirty_ = true;
    return true;
}

bool NarcArchiveWriter::renameEntry(const QByteArray& rawPath, const QByteArray& rawNewPath,
                                    QString* error)
{
    if (!active_ || !validPath(rawPath, true, error) || !validPath(rawNewPath, true, error))
        return false;
    QString oldPath;
    QString newPath;
    normalizePath(rawPath, true, &oldPath);
    normalizePath(rawNewPath, true, &newPath);
    if (oldPath == newPath) return true;
    const QString prefix = oldPath + QLatin1Char('/');
    bool found = false;
    for (const Entry& entry : entries_) {
        const QString name = QString::fromUtf8(entry.path);
        found = found || name == oldPath || name.startsWith(prefix);
    }
    if (!found) {
        if (error) *error = QStringLiteral("The NARC path to rename was not found.");
        return false;
    }
    if (newPath.startsWith(prefix)) {
        if (error) *error = QStringLiteral("A NARC directory cannot be moved inside itself.");
        return false;
    }
    std::vector<QByteArray> renamed(entries_.size());
    for (size_t i = 0; i < entries_.size(); ++i) {
        const QString name = QString::fromUtf8(entries_[i].path);
        const QString target = name == oldPath ? newPath
            : name.startsWith(prefix) ? newPath + name.mid(oldPath.size()) : name;
        renamed[i] = target.toUtf8();
        QString validationError;
        if (!validPath(renamed[i], entries_[i].directory, &validationError)) {
            if (error) *error = validationError;
            return false;
        }
    }
    const std::vector<Entry> original = entries_;
    for (size_t i = 0; i < entries_.size(); ++i) entries_[i].path = renamed[i];
    for (size_t i = 0; i < entries_.size(); ++i) {
        QString conflict;
        if (!pathAvailable(entries_[i].path, entries_[i].directory, int(i), &conflict)) {
            entries_ = original;
            if (error) *error = conflict;
            return false;
        }
    }
    QString parent = newPath.section(QLatin1Char('/'), 0, -2);
    while (!parent.isEmpty()) {
        bool exists = false;
        for (const Entry& entry : entries_)
            exists = exists || (entry.directory && QString::fromUtf8(entry.path) == parent);
        if (!exists) {
            Entry directory;
            directory.path = parent.toUtf8();
            directory.directory = true;
            entries_.push_back(std::move(directory));
        }
        parent = parent.section(QLatin1Char('/'), 0, -2);
    }
    dirty_ = true;
    return true;
}

bool NarcArchiveWriter::deleteEntry(const QByteArray& rawPath, bool recursive, QString* error)
{
    if (!active_ || !validPath(rawPath, true, error)) return false;
    QString path;
    normalizePath(rawPath, true, &path);
    const QString prefix = path + QLatin1Char('/');
    bool exact = false;
    bool children = false;
    for (const Entry& entry : entries_) {
        const QString name = QString::fromUtf8(entry.path);
        exact = exact || name == path;
        children = children || name.startsWith(prefix);
    }
    if (!exact && !children) {
        if (error) *error = QStringLiteral("The NARC path to delete was not found.");
        return false;
    }
    if (children && !recursive) {
        if (error) *error = QStringLiteral("The NARC directory is not empty.");
        return false;
    }
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
        [&](const Entry& entry) {
            const QString name = QString::fromUtf8(entry.path);
            return name == path || (recursive && name.startsWith(prefix));
        }), entries_.end());
    dirty_ = true;
    return true;
}

bool NarcArchiveWriter::write(QString* error)
{
    if (entries_.size() > kMaximumFiles + kMaximumDirectories) {
        if (error) *error = QStringLiteral("The NARC contains too many entries.");
        return false;
    }
    TreeNode root;
    root.directory = true;
    quint32 fileCount = 0;
    for (size_t i = 0; i < entries_.size(); ++i) {
        const Entry& entry = entries_[i];
        QString path;
        if (!normalizePath(entry.path, entry.directory, &path)) {
            if (error) *error = QStringLiteral("The NARC path is invalid.");
            return false;
        }
        const QStringList components = path.split(QLatin1Char('/'));
        TreeNode* node = &root;
        for (int c = 0; c < components.size(); ++c) {
            const QString& component = components.at(c);
            std::unique_ptr<TreeNode>& child = node->children[component];
            if (!child) {
                child.reset(new TreeNode);
                child->name = component;
            }
            node = child.get();
            const bool final = c + 1 == components.size();
            if (!final) {
                if (node->entryIndex >= 0 && !node->directory) {
                    if (error) *error = QStringLiteral("A NARC file conflicts with a directory path.");
                    return false;
                }
                node->directory = true;
            }
            if (final) {
                if ((entry.directory && node->entryIndex >= 0) ||
                    (!entry.directory && (node->directory || node->entryIndex >= 0 ||
                                          !node->children.empty()))) {
                    if (error) *error = QStringLiteral("Duplicate or conflicting NARC path.");
                    return false;
                }
                node->directory = entry.directory;
                node->entryIndex = int(i);
                if (!entry.directory) ++fileCount;
            }
        }
    }
    if (fileCount > kMaximumFiles) {
        if (error) *error = QStringLiteral("NARC file IDs exceed the format limit.");
        return false;
    }

    std::vector<TreeNode*> directories;
    std::function<void(TreeNode*)> collect = [&](TreeNode* directory) {
        directory->directoryId = quint16(directories.size());
        directories.push_back(directory);
        for (auto& child : directory->children)
            if (child.second->directory) collect(child.second.get());
    };
    collect(&root);
    if (directories.size() > kMaximumDirectories) {
        if (error) *error = QStringLiteral("NARC directory IDs exceed the format limit.");
        return false;
    }
    std::vector<const Entry*> files(fileCount, nullptr);
    quint32 nextFileId = 0;
    for (TreeNode* directory : directories) {
        directory->firstFileId = quint16(nextFileId);
        for (auto& child : directory->children) {
            TreeNode* node = child.second.get();
            if (!node->directory) {
                node->directoryId = quint16(nextFileId);
                files[nextFileId++] = &entries_[size_t(node->entryIndex)];
            }
        }
    }
    if (nextFileId != fileCount) {
        if (error) *error = QStringLiteral("Could not assign NARC file IDs.");
        return false;
    }
    QByteArray nameBody(int(directories.size() * 8), '\0');
    QByteArray subtables;
    for (size_t d = 0; d < directories.size(); ++d) {
        TreeNode* directory = directories[d];
        directory->subtableOffset = quint32(nameBody.size() + subtables.size());
        for (auto& child : directory->children) {
            TreeNode* node = child.second.get();
            QByteArray encoded;
            if (!validComponent(node->name, &encoded)) {
                if (error) *error = QStringLiteral("NARC names must round-trip through Shift-JIS.");
                return false;
            }
            subtables.append(char(encoded.size() | (node->directory ? 0x80 : 0)));
            subtables.append(encoded);
            if (node->directory) append16(&subtables, quint16(0xf000 + node->directoryId));
        }
        subtables.append('\0');
    }
    for (size_t d = 0; d < directories.size(); ++d) {
        TreeNode* directory = directories[d];
        char* record = nameBody.data() + d * 8;
        const quint32 offset = directory->subtableOffset;
        record[0] = char(offset);
        record[1] = char(offset >> 8);
        record[2] = char(offset >> 16);
        record[3] = char(offset >> 24);
        record[4] = char(directory->firstFileId);
        record[5] = char(directory->firstFileId >> 8);
        const quint16 parent = d == 0 ? quint16(directories.size())
            : quint16(0xf000 + [&] {
                for (size_t p = 0; p < directories.size(); ++p)
                    for (auto& child : directories[p]->children)
                        if (child.second.get() == directory) return quint16(p);
                return quint16(0);
            }());
        record[6] = char(parent);
        record[7] = char(parent >> 8);
    }
    QByteArray fnt = nameBody + subtables;
    while (fnt.size() % 4) fnt.append(char(0xff));

    const quint64 fatSize64 = 12 + quint64(fileCount) * 8;
    const quint64 fntSize64 = 8 + quint64(fnt.size());
    quint64 payloadSize = 0;
    for (const Entry* entry : files) {
        if (entry->size > 0xffffffffull - payloadSize) {
            if (error) *error = QStringLiteral("NARC file payloads exceed 32-bit offsets.");
            return false;
        }
        payloadSize += entry->size;
        if (payloadSize > 0xffffffffull - 3) {
            if (error) *error = QStringLiteral("NARC file payloads exceed 32-bit offsets.");
            return false;
        }
        payloadSize = (payloadSize + 3) & ~quint64(3);
    }
    const quint64 fileSize64 = 16 + fatSize64 + fntSize64 + 8 + payloadSize;
    if (fatSize64 > 0xffffffffull || fntSize64 > 0xffffffffull ||
        payloadSize + 8 > 0xffffffffull || fileSize64 > 0xffffffffull) {
        if (error) *error = QStringLiteral("The NARC exceeds 32-bit size limits.");
        return false;
    }

    QSaveFile output(path_);
    if (!output.open(QIODevice::WriteOnly)) {
        if (error) *error = output.errorString();
        return false;
    }
    QByteArray header("NARC", 4);
    if (alternateBeginning_) header.append(QByteArray::fromHex("feff0001"));
    else header.append(QByteArray::fromHex("fffe0100"));
    append32(&header, quint32(fileSize64));
    append16(&header, 16);
    append16(&header, 3);
    QByteArray fat;
    fat.append("BTAF", 4);
    append32(&fat, quint32(fatSize64));
    append16(&fat, quint16(fileCount));
    append16(&fat, 0);
    QByteArray fimgHeader("GMIF", 4);
    append32(&fimgHeader, quint32(payloadSize + 8));
    QByteArray fntHeader("BTNF", 4);
    append32(&fntHeader, quint32(fntSize64));
    QByteArray fatRecords;
    quint32 payloadOffset = 0;
    for (const Entry* entry : files) {
        append32(&fatRecords, payloadOffset);
        append32(&fatRecords, payloadOffset + quint32(entry->size));
        payloadOffset = (payloadOffset + quint32(entry->size) + 3) & ~quint32(3);
    }
    if (fatRecords.size() != int(fileCount * 8) ||
        !writeAll(&output, header.constData(), header.size()) ||
        !writeAll(&output, fat.constData(), fat.size()) ||
        !writeAll(&output, fatRecords.constData(), fatRecords.size()) ||
        !writeAll(&output, fntHeader.constData(), fntHeader.size()) ||
        !writeAll(&output, fnt.constData(), fnt.size()) ||
        !writeAll(&output, fimgHeader.constData(), fimgHeader.size())) {
        if (error) *error = output.errorString();
        return false;
    }
    QIODevice* stage = stage_.get();
    payloadOffset = 0;
    for (const Entry* entry : files) {
        if (entry->size && !copyRange(stage, &output, entry->dataOffset, entry->size)) {
            if (error) *error = output.errorString().isEmpty()
                ? QStringLiteral("Could not write a NARC payload.") : output.errorString();
            return false;
        }
        payloadOffset += quint32(entry->size);
        while (payloadOffset % 4) {
            if (!writeAll(&output, "\0", 1)) {
                if (error) *error = output.errorString();
                return false;
            }
            ++payloadOffset;
        }
    }
    if (!output.commit()) {
        if (error) *error = output.errorString();
        return false;
    }
    return true;
}

bool NarcArchiveWriter::finish(QString* error)
{
    if (!active_) {
        if (error) *error = QStringLiteral("No NARC operation is active.");
        return false;
    }
    if (!updating_ || dirty_) {
        if (!write(error)) return false;
    }
    abort();
    return true;
}

bool NarcArchiveWriter::canUpdate(const QString& path)
{
    NarcArchiveWriter probe;
    QString error;
    return probe.beginUpdate(path, &error);
}

} // namespace writer
} // namespace peare

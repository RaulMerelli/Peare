#include "NarcModule.h"

#include "../fs/QFileByteStore.h"

#include <QFile>
#include <QTextCodec>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <set>

namespace peare {
namespace {

const quint64 kNarcHeaderSize = 16;
const quint64 kSectionHeaderSize = 8;
const quint32 kMaximumDirectories = 4096;
const quint32 kMaximumFiles = 65536;

quint16 readLe16(const char* data)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data);
    return quint16(p[0]) | (quint16(p[1]) << 8);
}

quint32 readLe32(const char* data)
{
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data);
    return quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) |
           (quint32(p[3]) << 24);
}

bool readExact(const fs::IByteStore& source, qint64 offset, char* destination, int size)
{
    return offset >= 0 && size >= 0 && source.readExactlyChecked(
        offset, reinterpret_cast<std::uint8_t*>(destination), size);
}

bool inRange(quint64 offset, quint64 length, quint64 limit)
{
    return offset <= limit && length <= limit - offset;
}

struct Section {
    quint64 offset = 0;
    quint32 size = 0;
};

struct Header {
    quint32 fileSize = 0;
    quint16 blockCount = 0;
    bool bigEndianBeginning = false;
};

bool parseHeader(const QByteArray& bytes, quint64 sourceSize, Header* header)
{
    if (!header || bytes.size() < int(kNarcHeaderSize) ||
        bytes.left(4) != QByteArrayLiteral("NARC")) return false;

    const unsigned char bomFirst = static_cast<unsigned char>(bytes.at(4));
    const unsigned char bomSecond = static_cast<unsigned char>(bytes.at(5));
    const quint16 version = readLe16(bytes.constData() + 6);
    Header parsed;
    if (bomFirst == 0xff && bomSecond == 0xfe) {
        if (version != 1) return false;
    } else if (bomFirst == 0xfe && bomSecond == 0xff) {
        if (version != 0x0100) return false;
        parsed.bigEndianBeginning = true;
    } else {
        return false;
    }

    parsed.fileSize = readLe32(bytes.constData() + 8);
    const quint16 headerSize = readLe16(bytes.constData() + 12);
    parsed.blockCount = readLe16(bytes.constData() + 14);
    if (headerSize != kNarcHeaderSize || parsed.blockCount != 3 ||
        parsed.fileSize < kNarcHeaderSize || parsed.fileSize > sourceSize)
        return false;

    *header = parsed;
    return true;
}

bool readSection(const fs::IByteStore& source, quint64 fileSize, quint64 offset,
                 const char* expectedMagic, Section* section)
{
    if (!section || !inRange(offset, kSectionHeaderSize, fileSize)) return false;
    QByteArray header(int(kSectionHeaderSize), '\0');
    if (!readExact(source, qint64(offset), header.data(), header.size()) ||
        std::memcmp(header.constData(), expectedMagic, 4) != 0)
        return false;

    const quint32 size = readLe32(header.constData() + 4);
    if (size < kSectionHeaderSize || !inRange(offset, size, fileSize)) return false;
    section->offset = offset;
    section->size = size;
    return true;
}

QString decodeName(const QByteArray& bytes)
{
    QTextCodec* codec = QTextCodec::codecForName("Shift-JIS");
    return codec ? codec->toUnicode(bytes) : QString::fromLatin1(bytes);
}

bool validName(const QString& name)
{
    return !name.isEmpty() && name != QLatin1String(".") &&
           name != QLatin1String("..") && !name.contains(QLatin1Char('/')) &&
           !name.contains(QLatin1Char('\\')) && !name.contains(QChar(0));
}

bool parseFilenameTable(const QByteArray& table, quint32 fileCount,
                        std::map<quint32, QString>* names,
                        std::set<QString>* directories, QString* error)
{
    if (!names || !directories || !error) return false;
    names->clear();
    directories->clear();
    if (table.size() <= 8) return true;

    const quint32 directoryCount = readLe16(table.constData() + 6);
    if (directoryCount == 0 || directoryCount > kMaximumDirectories ||
        quint64(directoryCount) * 8 > quint64(table.size())) {
        *error = QStringLiteral("Invalid NARC filename directory table");
        return false;
    }

    std::set<quint32> visited;
    std::function<bool(quint32, const QString&)> visit =
        [&](quint32 directoryIndex, const QString& prefix) -> bool {
            if (directoryIndex >= directoryCount || !visited.insert(directoryIndex).second) {
                *error = QStringLiteral("Invalid NARC filename directory reference");
                return false;
            }
            const char* record = table.constData() + quint64(directoryIndex) * 8;
            const quint32 subtableOffset = readLe32(record);
            quint32 fileId = readLe16(record + 4);
            if (subtableOffset < directoryCount * 8 ||
                subtableOffset >= quint32(table.size())) {
                *error = QStringLiteral("Invalid NARC filename subtable offset");
                return false;
            }

            quint32 cursor = subtableOffset;
            bool terminated = false;
            while (cursor < quint32(table.size())) {
                const quint8 flags = quint8(table.at(int(cursor++)));
                if (flags == 0) {
                    terminated = true;
                    break;
                }
                const bool isDirectory = (flags & 0x80) != 0;
                const quint8 length = flags & 0x7f;
                if (length == 0 || length > quint32(table.size()) - cursor) {
                    *error = QStringLiteral("Invalid NARC filename entry");
                    return false;
                }
                const QString name = decodeName(table.mid(int(cursor), length));
                cursor += length;
                if (!validName(name)) {
                    *error = QStringLiteral("Invalid NARC filename");
                    return false;
                }
                const QString path = prefix.isEmpty() ? name
                    : prefix + QLatin1Char('/') + name;

                if (isDirectory) {
                    if (quint32(table.size()) - cursor < 2) {
                        *error = QStringLiteral("Truncated NARC directory reference");
                        return false;
                    }
                    const quint32 childId = readLe16(table.constData() + cursor);
                    cursor += 2;
                    directories->insert(path);
                    if (childId < 0xf000 || childId - 0xf000 >= directoryCount ||
                        !visit(childId - 0xf000, path)) return false;
                } else {
                    if (fileId >= fileCount || names->count(fileId) != 0) {
                        *error = QStringLiteral("Invalid NARC file ID in filename table");
                        return false;
                    }
                    names->insert(std::make_pair(fileId, path));
                    ++fileId;
                }
            }
            if (!terminated) {
                *error = QStringLiteral("Unterminated NARC filename subtable");
                return false;
            }
            return true;
        };

    if (!visit(0, QString())) return false;
    if (visited.size() != directoryCount) {
        *error = QStringLiteral("NARC filename table contains unreachable directories");
        return false;
    }
    return true;
}

} // namespace

bool NarcModule::hasHeader(const QByteArray& data)
{
    Header header;
    return parseHeader(data, std::numeric_limits<quint32>::max(), &header);
}

ModulePtr NarcModule::open(const QString& path)
{
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

ModulePtr NarcModule::open(const QByteArray& data, const QString& name)
{
    fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    return open(source, name);
}

ModulePtr NarcModule::open(const fs::ByteStorePtr& source, const QString& name)
{
    std::unique_ptr<NarcModule> module(new NarcModule());
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::NARC;

    if (!source || !source->validate() || source->capacity() < qint64(kNarcHeaderSize)) {
        module->info_.error = QStringLiteral("Truncated NARC header");
        return ModulePtr(module.release());
    }

    QByteArray headerBytes(int(kNarcHeaderSize), '\0');
    Header header;
    if (!readExact(*source, 0, headerBytes.data(), headerBytes.size()) ||
        !parseHeader(headerBytes, quint64(source->capacity()), &header)) {
        module->info_.error = QStringLiteral("Invalid NARC header");
        return ModulePtr(module.release());
    }

    Section fatb;
    Section fntb;
    Section fimg;
    quint64 cursor = kNarcHeaderSize;
    if (!readSection(*source, header.fileSize, cursor, "BTAF", &fatb)) {
        module->info_.error = QStringLiteral("Invalid NARC FATB section");
        return ModulePtr(module.release());
    }
    cursor += fatb.size;
    if (!readSection(*source, header.fileSize, cursor, "BTNF", &fntb)) {
        module->info_.error = QStringLiteral("Invalid NARC FNTB section");
        return ModulePtr(module.release());
    }
    cursor += fntb.size;
    if (!readSection(*source, header.fileSize, cursor, "GMIF", &fimg) ||
        cursor + fimg.size != header.fileSize) {
        module->info_.error = QStringLiteral("Invalid NARC GMIF section");
        return ModulePtr(module.release());
    }

    if (fatb.size < 12) {
        module->info_.error = QStringLiteral("Truncated NARC FATB data");
        return ModulePtr(module.release());
    }
    QByteArray fatHeader(4, '\0');
    if (!readExact(*source, qint64(fatb.offset + 8), fatHeader.data(), fatHeader.size())) {
        module->info_.error = QStringLiteral("Truncated NARC FATB data");
        return ModulePtr(module.release());
    }
    const quint32 fileCount = readLe16(fatHeader.constData());
    if (readLe16(fatHeader.constData() + 2) != 0 || fileCount > kMaximumFiles ||
        fatb.size != 12 + quint64(fileCount) * 8) {
        module->info_.error = QStringLiteral("Invalid NARC FATB dimensions");
        return ModulePtr(module.release());
    }

    const quint64 fimgDataOffset = fimg.offset + kSectionHeaderSize;
    const quint64 fimgDataSize = fimg.size - kSectionHeaderSize;
    if (fntb.size - kSectionHeaderSize > quint64(std::numeric_limits<int>::max())) {
        module->info_.error = QStringLiteral("NARC filename table is too large");
        return ModulePtr(module.release());
    }
    QByteArray filenameTable(int(fntb.size - kSectionHeaderSize), '\0');
    if (!filenameTable.isEmpty() && !readExact(*source,
            qint64(fntb.offset + kSectionHeaderSize), filenameTable.data(), filenameTable.size())) {
        module->info_.error = QStringLiteral("Truncated NARC filename table");
        return ModulePtr(module.release());
    }

    std::map<quint32, QString> names;
    std::set<QString> directories;
    QString error;
    if (!parseFilenameTable(filenameTable, fileCount, &names, &directories, &error)) {
        module->info_.error = error;
        return ModulePtr(module.release());
    }

    if (fileCount > quint32(std::numeric_limits<int>::max())) {
        module->info_.error = QStringLiteral("NARC contains too many files");
        return ModulePtr(module.release());
    }
    for (quint32 fileId = 0; fileId < fileCount; ++fileId) {
        QByteArray fatEntry(8, '\0');
        if (!readExact(*source, qint64(fatb.offset + 12 + quint64(fileId) * 8),
                       fatEntry.data(), fatEntry.size())) {
            module->resources_.clear();
            module->info_.error = QStringLiteral("Truncated NARC FAT entry");
            return ModulePtr(module.release());
        }
        const quint32 start = readLe32(fatEntry.constData());
        const quint32 end = readLe32(fatEntry.constData() + 4);
        if (start > end || !inRange(start, quint64(end) - start, fimgDataSize)) {
            module->resources_.clear();
            module->info_.error = QStringLiteral("NARC file data range is invalid");
            return ModulePtr(module.release());
        }

        ResourceEntry entry;
        entry.type = QStringLiteral("NARC_FILE");
        const std::map<quint32, QString>::const_iterator name = names.find(fileId);
        entry.name = name == names.end()
            ? QStringLiteral("file_%1").arg(fileId, 4, 10, QLatin1Char('0')) : name->second;
        entry.dataOffset = fimgDataOffset + start;
        entry.dataSize = quint64(end) - start;
        entry.format = ModuleFormat::Unknown;
        entry.isEmbeddedFile = true;
        entry.content = std::make_shared<fs::SubStore>(source, qint64(entry.dataOffset),
                                                        qint64(entry.dataSize));
        module->resources_.append(std::move(entry));
    }

    for (const QString& path : directories) {
        ResourceEntry entry;
        entry.type = QStringLiteral("NARC_DIR");
        entry.name = path.section(QLatin1Char('/'), -1);
        entry.hierarchyPath = path.split(QLatin1Char('/'));
        entry.hierarchyPath.removeLast();
        entry.format = ModuleFormat::NARC;
        entry.isDirectory = true;
        module->resources_.append(std::move(entry));
    }

    module->info_.description = QStringLiteral("Nintendo DS NARC archive (%1 files%2)")
        .arg(fileCount)
        .arg(header.bigEndianBeginning ? QStringLiteral(", big-endian header") : QString());
    return ModulePtr(module.release());
}

} // namespace peare

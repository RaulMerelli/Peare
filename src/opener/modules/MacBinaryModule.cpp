#include "MacBinaryModule.h"

#include "../fs/QFileByteStore.h"

#include <QFile>
#include <QTextCodec>
#include <limits>
#include <memory>

namespace peare {
namespace {

const quint64 kHeaderSize = 128;
const quint64 kChunkSize = 128;
const quint32 kV3Signature = 0x6D42494E;
const quint64 kTrailingLimit = 8192;

quint16 readBe16(const QByteArray& data, int offset)
{
    return (quint16(uchar(data.at(offset))) << 8) | quint16(uchar(data.at(offset + 1)));
}

quint32 readBe32(const QByteArray& data, int offset)
{
    return (quint32(uchar(data.at(offset))) << 24) |
           (quint32(uchar(data.at(offset + 1))) << 16) |
           (quint32(uchar(data.at(offset + 2))) << 8) |
           quint32(uchar(data.at(offset + 3)));
}

quint64 roundUp(quint64 value)
{
    return (value + kChunkSize - 1) & ~(kChunkSize - 1);
}

quint16 crc16Xmodem(const QByteArray& data, int length)
{
    quint16 crc = 0;
    for (int i = 0; i < length; ++i) {
        crc ^= quint16(uchar(data.at(i))) << 8;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 0x8000) ? quint16((crc << 1) ^ 0x1021) : quint16(crc << 1);
    }
    return crc;
}

bool readExact(const fs::IByteStore& source, qint64 offset, char* destination, int size)
{
    return offset >= 0 && size >= 0 && source.readExactlyChecked(
        offset, reinterpret_cast<std::uint8_t*>(destination), size);
}

struct HeaderInfo {
    quint32 dataLength = 0;
    quint32 resourceLength = 0;
    quint16 secondaryLength = 0;
    quint16 commentLength = 0;
    quint64 secondaryOffset = kHeaderSize;
    quint64 dataOffset = kHeaderSize;
    quint64 resourceOffset = kHeaderSize;
    quint64 commentOffset = kHeaderSize;
    quint64 minimumSize = kHeaderSize;
    quint64 paddedSize = kHeaderSize;
    quint8 version = 1;
    QString fileName;
};

bool parseHeader(const QByteArray& header, qint64 sourceSize, HeaderInfo* info)
{
    if (!info || header.size() < int(kHeaderSize) || uchar(header.at(0)) != 0)
        return false;

    const quint8 nameLength = uchar(header.at(1));
    if (nameLength == 0 || nameLength >= 64 || uchar(header.at(74)) != 0 ||
        uchar(header.at(82)) != 0)
        return false;

    const quint32 dataLength = readBe32(header, 83);
    const quint32 resourceLength = readBe32(header, 87);
    if ((dataLength & 0x80000000u) != 0 || (resourceLength & 0x80000000u) != 0)
        return false;

    HeaderInfo parsed;
    parsed.dataLength = dataLength;
    parsed.resourceLength = resourceLength;
    const quint8 creatorVersion = uchar(header.at(122));
    const quint8 minimumVersion = uchar(header.at(123));
    const quint32 signature = readBe32(header, 102);
    const quint16 storedCrc = readBe16(header, 124);
    if (creatorVersion == 0x81 || creatorVersion == 0x82) {
        if (minimumVersion < 0x81 || minimumVersion > creatorVersion ||
            storedCrc != crc16Xmodem(header, 124))
            return false;
        if (creatorVersion == 0x82 && signature != kV3Signature)
            return false;
        parsed.version = creatorVersion == 0x82 ? 3 : 2;
        parsed.secondaryLength = readBe16(header, 120);
        parsed.commentLength = readBe16(header, 99);
    }

    if (dataLength == 0 && resourceLength == 0 && parsed.version == 1)
        return false;

    const QByteArray rawName = header.mid(2, nameLength);
    if (rawName.contains('\0')) return false;
    QTextCodec* macRoman = QTextCodec::codecForName("macintosh");
    parsed.fileName = macRoman ? macRoman->toUnicode(rawName) : QString::fromLatin1(rawName);

    quint64 cursor = kHeaderSize;
    parsed.secondaryOffset = cursor;
    if (parsed.secondaryLength != 0) {
        parsed.minimumSize = cursor + parsed.secondaryLength;
        cursor += roundUp(parsed.secondaryLength);
    }

    parsed.dataOffset = cursor;
    if (dataLength != 0) {
        parsed.minimumSize = cursor + dataLength;
        cursor += roundUp(dataLength);
    }

    parsed.resourceOffset = cursor;
    if (resourceLength != 0) {
        parsed.minimumSize = cursor + resourceLength;
        cursor += roundUp(resourceLength);
    }

    parsed.commentOffset = cursor;
    if (parsed.commentLength != 0) {
        parsed.minimumSize = cursor + parsed.commentLength;
        cursor += roundUp(parsed.commentLength);
    }
    parsed.paddedSize = cursor;

    if (sourceSize >= 0 && (quint64(sourceSize) < parsed.minimumSize ||
        quint64(sourceSize) > parsed.paddedSize + kTrailingLimit))
        return false;

    *info = parsed;
    return true;
}

void appendEntry(QVector<ResourceEntry>* resources, const fs::ByteStorePtr& source,
                 const QString& name, const QString& type, quint64 offset, quint64 length,
                 bool embedded)
{
    ResourceEntry entry;
    entry.name = name;
    entry.type = type;
    entry.dataOffset = offset;
    entry.dataSize = length;
    entry.format = ModuleFormat::Unknown;
    entry.isEmbeddedFile = embedded;
    entry.content = std::make_shared<fs::SubStore>(source, qint64(offset), qint64(length));
    resources->append(std::move(entry));
}

bool parseFile(const fs::ByteStorePtr& source, HeaderInfo* info,
               QVector<ResourceEntry>* resources)
{
    if (!source || !info || !resources || !source->validate() ||
        source->capacity() < qint64(kHeaderSize))
        return false;

    QByteArray header(int(kHeaderSize), '\0');
    if (!readExact(*source, 0, header.data(), header.size()) ||
        !parseHeader(header, source->capacity(), info))
        return false;

    appendEntry(resources, source, "Header", "MACBINARY_HEADER", 0, kHeaderSize, false);
    if (info->secondaryLength != 0)
        appendEntry(resources, source, "Secondary Header", "MACBINARY_SECONDARY_HEADER",
                    info->secondaryOffset, info->secondaryLength, false);
    if (info->dataLength != 0)
        appendEntry(resources, source, "Data Fork", "MACBINARY_DATA_FORK",
                    info->dataOffset, info->dataLength, true);
    if (info->resourceLength != 0)
        appendEntry(resources, source, "Resource Fork", "MACBINARY_RESOURCE_FORK",
                    info->resourceOffset, info->resourceLength, true);
    if (info->commentLength != 0)
        appendEntry(resources, source, "Get Info Comment", "MACBINARY_COMMENT",
                    info->commentOffset, info->commentLength, false);
    if (quint64(source->capacity()) > info->paddedSize)
        appendEntry(resources, source, "Trailing Data", "MACBINARY_TRAILING",
                    info->paddedSize, quint64(source->capacity()) - info->paddedSize, false);
    return true;
}

} // namespace

bool MacBinaryModule::hasHeader(const QByteArray& data, qint64 sourceSize)
{
    HeaderInfo info;
    return parseHeader(data, sourceSize, &info);
}

ModulePtr MacBinaryModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr MacBinaryModule::open(const QByteArray& data, const QString& sourceName)
{
    fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    return open(source, sourceName);
}

ModulePtr MacBinaryModule::open(const fs::ByteStorePtr& source, const QString& sourceName)
{
    std::unique_ptr<MacBinaryModule> module(new MacBinaryModule());
    module->info_.filePath = sourceName;
    HeaderInfo header;
    if (!parseFile(source, &header, &module->resources_)) {
        module->info_.error = QStringLiteral("Invalid or unsupported MacBinary file");
        return ModulePtr(module.release());
    }

    module->info_.format = ModuleFormat::MAC_BINARY;
    module->info_.description = QStringLiteral("MacBinary %1; %2")
        .arg(header.version)
        .arg(header.fileName);
    return ModulePtr(module.release());
}

} // namespace peare

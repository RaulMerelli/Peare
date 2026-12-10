#include "UefiFirmwareVolumeModule.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace peare {
namespace {

const std::uint64_t kFixedHeaderSize = 56;
const std::uint64_t kMinimumHeaderSize = 72;
const std::uint64_t kFfsHeaderSize = 24;
const std::uint32_t kFvSignature = 0x4856465fu;
const std::uint32_t kFvErasePolarity = 0x00000800u;
const std::uint8_t kFfsLargeFile = 0x01;
const std::uint8_t kFfsHeaderValid = 0x02;
const std::uint8_t kFfsDataValid = 0x04;
const std::uint8_t kFfsChecksum = 0x40;
const std::uint8_t kFfsDeleted = 0x10;
const std::uint8_t kFfsHeaderInvalid = 0x20;
const std::uint32_t kMaxBlockMapEntries = 4096;
const std::uint32_t kMaxFiles = 1000000;
const std::uint32_t kMaxSectionsPerFile = 100000;
const std::uint64_t kMaxHeaderSize = 1024u * 1024u;

struct Header {
    QByteArray fileSystemGuid;
    std::uint64_t length = 0;
    std::uint32_t attributes = 0;
    std::uint16_t headerLength = 0;
    std::uint16_t checksum = 0;
    std::uint16_t extendedHeaderOffset = 0;
    std::uint8_t revision = 0;
    std::uint32_t blockCount = 0;
};

std::uint16_t readLe16(const QByteArray& data, int offset)
{
    return std::uint16_t(uchar(data.at(offset))) |
        (std::uint16_t(uchar(data.at(offset + 1))) << 8);
}

std::uint32_t readLe24(const QByteArray& data, int offset)
{
    return std::uint32_t(uchar(data.at(offset))) |
        (std::uint32_t(uchar(data.at(offset + 1))) << 8) |
        (std::uint32_t(uchar(data.at(offset + 2))) << 16);
}

std::uint32_t readLe32(const QByteArray& data, int offset)
{
    return std::uint32_t(uchar(data.at(offset))) |
        (std::uint32_t(uchar(data.at(offset + 1))) << 8) |
        (std::uint32_t(uchar(data.at(offset + 2))) << 16) |
        (std::uint32_t(uchar(data.at(offset + 3))) << 24);
}

std::uint64_t readLe64(const QByteArray& data, int offset)
{
    return std::uint64_t(readLe32(data, offset)) |
        (std::uint64_t(readLe32(data, offset + 4)) << 32);
}

bool readStore(const fs::ByteStorePtr& source, std::uint64_t offset,
               std::uint64_t size, QByteArray* data)
{
    if (!source || !data || size > std::uint64_t(std::numeric_limits<int>::max()) ||
        offset > std::uint64_t(std::numeric_limits<std::int64_t>::max()) ||
        size > std::uint64_t(std::numeric_limits<std::int64_t>::max()) - offset)
        return false;
    data->resize(int(size));
    return !size || source->readExactlyChecked(static_cast<std::int64_t>(offset),
        reinterpret_cast<std::uint8_t*>(data->data()), data->size());
}

bool rangeFits(std::uint64_t offset, std::uint64_t size, std::uint64_t limit);

bool checksum8(const fs::ByteStorePtr& source, std::uint64_t offset,
               std::uint64_t size, std::uint8_t initial, std::uint8_t* result)
{
    if (!source || !result || !rangeFits(offset, size,
            std::uint64_t(std::max<std::int64_t>(0, source->capacity()))))
        return false;
    const std::uint64_t chunkSize = 64u * 1024u;
    QByteArray chunk;
    std::uint32_t sum = initial;
    while (size) {
        const std::uint64_t count = std::min(size, chunkSize);
        if (!readStore(source, offset, count, &chunk)) return false;
        for (int i = 0; i < chunk.size(); ++i)
            sum += uchar(chunk.at(i));
        offset += count;
        size -= count;
    }
    *result = std::uint8_t(sum & 0xffu);
    return true;
}

bool rangeFits(std::uint64_t offset, std::uint64_t size, std::uint64_t limit)
{
    return offset <= limit && size <= limit - offset;
}

std::uint64_t alignTo(std::uint64_t value, std::uint64_t alignment)
{
    if (value > std::numeric_limits<std::uint64_t>::max() - (alignment - 1))
        return std::numeric_limits<std::uint64_t>::max();
    return (value + alignment - 1) & ~(alignment - 1);
}

bool isErased(const QByteArray& data, char fill)
{
    for (int i = 0; i < data.size(); ++i)
        if (data.at(i) != fill) return false;
    return true;
}

bool readHeader(const QByteArray& raw, Header* header)
{
    if (!header || raw.size() < int(kFixedHeaderSize) ||
        readLe32(raw, 40) != kFvSignature)
        return false;

    Header result;
    result.fileSystemGuid = raw.mid(16, 16);
    result.length = readLe64(raw, 32);
    result.attributes = readLe32(raw, 44);
    result.headerLength = readLe16(raw, 48);
    result.checksum = readLe16(raw, 50);
    result.extendedHeaderOffset = readLe16(raw, 52);
    result.revision = std::uint8_t(uchar(raw.at(55)));
    if (result.length < kMinimumHeaderSize || result.headerLength < kMinimumHeaderSize ||
        result.headerLength > result.length || result.revision != 2)
        return false;

    std::uint64_t mapTotal = 0;
    std::uint64_t mapOffset = kFixedHeaderSize;
    bool mapTerminated = false;
    for (std::uint32_t i = 0; i < kMaxBlockMapEntries; ++i) {
        if (mapOffset + 8 > result.headerLength || mapOffset + 8 > std::uint64_t(raw.size()))
            return false;
        const std::uint32_t blocks = readLe32(raw, int(mapOffset));
        const std::uint32_t blockLength = readLe32(raw, int(mapOffset + 4));
        mapOffset += 8;
        if (blocks == 0 && blockLength == 0) {
            if (mapTotal != result.length) return false;
            result.blockCount = i;
            mapTerminated = true;
            break;
        }
        if (blocks == 0 || blockLength == 0 || mapTotal > result.length ||
            std::uint64_t(blocks) > (result.length - mapTotal) / blockLength)
            return false;
        mapTotal += std::uint64_t(blocks) * blockLength;
        if (i + 1 == kMaxBlockMapEntries) return false;
    }
    if (!mapTerminated || !result.blockCount) return false;

    if (result.extendedHeaderOffset) {
        if (result.extendedHeaderOffset < mapOffset ||
            !rangeFits(result.extendedHeaderOffset, 20, result.length))
            return false;
    }
    *header = result;
    return true;
}

bool validateHeaderChecksum(const QByteArray& header)
{
    if (header.size() < int(kMinimumHeaderSize) || (header.size() & 1)) return false;
    std::uint32_t sum = 0;
    for (int i = 0; i < header.size(); i += 2)
        sum += readLe16(header, i);
    return (sum & 0xffffu) == 0;
}

QString guidString(const QByteArray& guid)
{
    if (guid.size() != 16) return QStringLiteral("unknown");
    const std::uint32_t a = readLe32(guid, 0);
    const std::uint16_t b = readLe16(guid, 4);
    const std::uint16_t c = readLe16(guid, 6);
    return QStringLiteral("%1-%2-%3-%4-%5")
        .arg(a, 8, 16, QLatin1Char('0')).arg(b, 4, 16, QLatin1Char('0'))
        .arg(c, 4, 16, QLatin1Char('0'))
        .arg(QString::fromLatin1(guid.mid(8, 2).toHex()))
        .arg(QString::fromLatin1(guid.mid(10, 6).toHex()));
}

QString fileSystemName(const QByteArray& guid)
{
    if (guid == QByteArray::fromHex("78e58c8c3d8a1c4f9935896185c32dd3"))
        return QStringLiteral("FFS2");
    if (guid == QByteArray::fromHex("7ac07354cb3dca4dbd6f1e9689e7349a"))
        return QStringLiteral("FFS3");
    return QStringLiteral("unknown file system");
}

QString fileTypeName(std::uint8_t type)
{
    switch (type) {
    case 0x01: return QStringLiteral("RAW");
    case 0x02: return QStringLiteral("PEI core");
    case 0x03: return QStringLiteral("DXE core");
    case 0x04: return QStringLiteral("PEIM");
    case 0x05: return QStringLiteral("DXE driver");
    case 0x06: return QStringLiteral("combined PEIM/DXE");
    case 0x07: return QStringLiteral("application");
    case 0x08: return QStringLiteral("firmware volume driver");
    case 0x09: return QStringLiteral("firmware volume image");
    case 0x0a: return QStringLiteral("freeform");
    case 0x0b: return QStringLiteral("raw capsule");
    case 0x0c: return QStringLiteral("guid-defined capsule");
    case 0x0d: return QStringLiteral("firmware volume image");
    case 0xf0: return QStringLiteral("padding");
    default: return QStringLiteral("type 0x%1").arg(type, 2, 16, QLatin1Char('0'));
    }
}

QString sectionTypeName(std::uint8_t type)
{
    switch (type) {
    case 0x01: return QStringLiteral("Compression");
    case 0x02: return QStringLiteral("GUID-defined");
    case 0x03: return QStringLiteral("Disposable");
    case 0x10: return QStringLiteral("PE32");
    case 0x11: return QStringLiteral("PIC");
    case 0x12: return QStringLiteral("TE");
    case 0x13: return QStringLiteral("DXE dependency");
    case 0x14: return QStringLiteral("Version");
    case 0x15: return QStringLiteral("User interface");
    case 0x16: return QStringLiteral("Compatibility16");
    case 0x17: return QStringLiteral("Firmware volume image");
    case 0x18: return QStringLiteral("Freeform GUID");
    case 0x19: return QStringLiteral("Raw");
    case 0x1b: return QStringLiteral("PEI dependency");
    default: return QStringLiteral("type 0x%1").arg(type, 2, 16, QLatin1Char('0'));
    }
}

void appendEntry(QVector<ResourceEntry>* resources, const fs::ByteStorePtr& source,
                 const QString& type, const QString& name, const QStringList& hierarchy,
                 std::uint64_t offset, std::uint64_t size, bool nestedCandidate = false)
{
    if (!size) return;
    ResourceEntry entry;
    entry.type = type;
    entry.name = name;
    entry.format = ModuleFormat::UEFI_FIRMWARE_VOLUME;
    entry.hierarchyPath = hierarchy;
    entry.dataOffset = offset;
    entry.dataSize = size;
    entry.content = std::make_shared<fs::SubStore>(
        source, static_cast<std::int64_t>(offset), static_cast<std::int64_t>(size));
    entry.isEmbeddedFile = nestedCandidate;
    resources->append(std::move(entry));
}

bool parseSections(const fs::ByteStorePtr& source, std::uint64_t fileOffset,
                   std::uint64_t fileSize, const QString& guid, std::uint8_t fileType,
                   QVector<ResourceEntry>* resources, QString* error)
{
    if (fileType == 0x01 || fileType == 0xf0) return true;
    std::uint64_t offset = fileOffset;
    std::uint32_t index = 0;
    while (offset < fileOffset + fileSize) {
        const std::uint64_t remaining = fileOffset + fileSize - offset;
        if (remaining < 4) {
            QByteArray tail;
            if (!readStore(source, offset, remaining, &tail) ||
                (!isErased(tail, char(0x00)) && !isErased(tail, char(0xff)))) {
                *error = QStringLiteral("FFS section padding is truncated or invalid");
                return false;
            }
            break;
        }
        QByteArray raw;
        if (!readStore(source, offset, std::min<std::uint64_t>(8, remaining), &raw)) {
            *error = QStringLiteral("Could not read an FFS section header");
            return false;
        }
        if (isErased(raw, char(0xff)) || isErased(raw, char(0x00))) {
            QByteArray padding;
            if (!readStore(source, offset, remaining, &padding) ||
                (!isErased(padding, char(0x00)) && !isErased(padding, char(0xff)))) {
                *error = QStringLiteral("FFS section padding contains non-padding data");
                return false;
            }
            break;
        }
        const std::uint32_t shortSize = readLe24(raw, 0);
        const std::uint8_t type = std::uint8_t(uchar(raw.at(3)));
        const std::uint64_t headerSize = shortSize == 0xffffffu ? 8 : 4;
        if (shortSize == 0xffffffu && remaining < 8) {
            *error = QStringLiteral("FFS extended section header is truncated");
            return false;
        }
        const std::uint64_t sectionSize = shortSize == 0xffffffu ?
            readLe32(raw, 4) : shortSize;
        if (sectionSize < headerSize || sectionSize > remaining ||
            ++index > kMaxSectionsPerFile) {
            *error = QStringLiteral("FFS section length or count is invalid");
            return false;
        }
        const std::uint64_t payloadOffset = offset + headerSize;
        const std::uint64_t payloadSize = sectionSize - headerSize;
        const bool nested = type == 0x10 || type == 0x11 || type == 0x12 ||
            type == 0x17 || type == 0x19;
        const QString label = QStringLiteral("%1 section %2")
            .arg(sectionTypeName(type)).arg(index);
        const QStringList path = QStringList() << QStringLiteral("Files") << guid <<
            QStringLiteral("Sections");
        appendEntry(resources, source, QStringLiteral("UEFI_FV_SECTION"), label,
                    path, payloadOffset, payloadSize, nested);
        offset = alignTo(offset + sectionSize, 4);
        if (offset == std::numeric_limits<std::uint64_t>::max() ||
            offset > fileOffset + fileSize) {
            *error = QStringLiteral("FFS section alignment exceeds the file bounds");
            return false;
        }
    }
    return true;
}

bool parse(const fs::ByteStorePtr& source, ModuleInfo* info,
           QVector<ResourceEntry>* resources)
{
    if (!source || !source->validate() || source->capacity() < std::int64_t(kMinimumHeaderSize)) {
        info->error = QStringLiteral("UEFI firmware volume is shorter than its minimum header");
        return false;
    }
    QByteArray fixed;
    if (!readStore(source, 0, kFixedHeaderSize, &fixed)) {
        info->error = QStringLiteral("Could not read the UEFI firmware volume header");
        return false;
    }
    const std::uint16_t headerLength = readLe16(fixed, 48);
    if (headerLength < kMinimumHeaderSize || headerLength > kMaxHeaderSize ||
        headerLength > std::uint64_t(source->capacity())) {
        info->error = QStringLiteral("UEFI firmware volume header length is invalid");
        return false;
    }
    QByteArray rawHeader;
    if (!readStore(source, 0, headerLength, &rawHeader)) {
        info->error = QStringLiteral("Could not read the complete UEFI firmware volume header");
        return false;
    }
    Header header;
    if (!readHeader(rawHeader, &header)) {
        info->error = QStringLiteral("Invalid UEFI firmware volume signature, block map, or lengths");
        return false;
    }
    if (header.length > std::uint64_t(source->capacity()) ||
        header.headerLength > kMaxHeaderSize) {
        info->error = QStringLiteral("UEFI firmware volume exceeds the input or header limit");
        return false;
    }
    if (!validateHeaderChecksum(rawHeader)) {
        info->error = QStringLiteral("UEFI firmware volume header checksum is invalid");
        return false;
    }
    std::uint32_t extHeaderSize = 0;
    if (header.extendedHeaderOffset) {
        QByteArray extHeader;
        if (!readStore(source, header.extendedHeaderOffset, 20, &extHeader)) {
            info->error = QStringLiteral("UEFI firmware volume extended header is truncated");
            return false;
        }
        extHeaderSize = readLe32(extHeader, 16);
        if (extHeaderSize < 20 ||
            !rangeFits(header.extendedHeaderOffset, extHeaderSize, header.length)) {
            info->error = QStringLiteral("UEFI firmware volume extended header is invalid");
            return false;
        }
        appendEntry(resources, source, QStringLiteral("UEFI_FV_EXT_HEADER"),
                    QStringLiteral("Extended volume header"), QStringList(),
                    header.extendedHeaderOffset, extHeaderSize);
    }
    appendEntry(resources, source, QStringLiteral("UEFI_FV_HEADER"),
                QStringLiteral("Firmware volume header"), QStringList(), 0,
                header.headerLength);

    const bool ffs = fileSystemName(header.fileSystemGuid) == QStringLiteral("FFS2") ||
        fileSystemName(header.fileSystemGuid) == QStringLiteral("FFS3");
    if (!ffs) {
        info->description = QStringLiteral("UEFI firmware volume; file system GUID %1; %2 bytes")
            .arg(guidString(header.fileSystemGuid)).arg(header.length);
        return true;
    }

    const char erasedByte = (header.attributes & kFvErasePolarity) ? char(0xff) : char(0x00);
    const std::uint64_t firstDataOffset = header.extendedHeaderOffset
        ? std::max<std::uint64_t>(header.headerLength,
              std::uint64_t(header.extendedHeaderOffset) + extHeaderSize)
        : header.headerLength;
    std::uint64_t offset = alignTo(firstDataOffset, 8);
    std::uint32_t fileIndex = 0;
    std::uint32_t activeFileCount = 0;
    while (offset + kFfsHeaderSize <= header.length) {
        QByteArray rawFile;
        if (!readStore(source, offset, kFfsHeaderSize, &rawFile)) {
            info->error = QStringLiteral("Could not read an FFS file header");
            return false;
        }
        if (isErased(rawFile, erasedByte)) break;
        const QByteArray guidBytes = rawFile.left(16);
        const QString guid = guidString(guidBytes);
        const std::uint8_t type = std::uint8_t(uchar(rawFile.at(18)));
        const std::uint8_t attributes = std::uint8_t(uchar(rawFile.at(19)));
        const std::uint32_t shortSize = readLe24(rawFile, 20);
        const std::uint8_t storedState = std::uint8_t(uchar(rawFile.at(23)));
        const std::uint8_t state = storedState ^ (erasedByte == char(0xff) ? 0xff : 0x00);
        std::uint64_t fileSize = shortSize;
        std::uint64_t fileHeaderSize = kFfsHeaderSize;
        if ((attributes & kFfsLargeFile) && shortSize != 0) {
            info->error = QStringLiteral("Large FFS file has a nonzero short size");
            return false;
        }
        if ((attributes & kFfsLargeFile) &&
            header.fileSystemGuid == QByteArray::fromHex("78e58c8c3d8a1c4f9935896185c32dd3")) {
            info->error = QStringLiteral("FFS2 volume cannot contain a large FFS file");
            return false;
        }
        if ((attributes & kFfsLargeFile) && shortSize == 0) {
            QByteArray extended;
            if (!readStore(source, offset, 32, &extended)) {
                info->error = QStringLiteral("Large FFS file header is truncated");
                return false;
            }
            fileSize = readLe64(extended, 24);
            fileHeaderSize = 32;
        }
        if (fileSize < fileHeaderSize || !rangeFits(offset, fileSize, header.length) ||
            ++fileIndex > kMaxFiles) {
            info->error = QStringLiteral("FFS file size or file count is invalid");
            return false;
        }
        const bool active = (state & (kFfsHeaderValid | kFfsDataValid)) ==
                (kFfsHeaderValid | kFfsDataValid) &&
            !(state & (kFfsDeleted | kFfsHeaderInvalid));
        if (active && (state & kFfsHeaderValid)) {
            QByteArray checksumHeader = rawFile;
            if (fileHeaderSize == 32 && !readStore(source, offset, 32, &checksumHeader)) {
                info->error = QStringLiteral("Large FFS file header is truncated");
                return false;
            }
            checksumHeader[17] = 0;
            checksumHeader[23] = 0;
            std::uint32_t checksum = 0;
            for (int i = 0; i < checksumHeader.size(); ++i)
                checksum += uchar(checksumHeader.at(i));
            if ((checksum & 0xffu) != 0) {
                info->error = QStringLiteral("FFS file header checksum is invalid");
                return false;
            }
            if (attributes & kFfsChecksum) {
                const std::uint64_t payloadSize = fileSize - fileHeaderSize;
                std::uint8_t dataChecksum = 0;
                if (!checksum8(source, offset + fileHeaderSize, payloadSize,
                               uchar(rawFile.at(17)), &dataChecksum)) {
                    info->error = QStringLiteral("Could not read checksummed FFS file data");
                    return false;
                }
                if (dataChecksum != 0) {
                    info->error = QStringLiteral("FFS file data checksum is invalid");
                    return false;
                }
            } else if (uchar(rawFile.at(17)) != 0xaa) {
                info->error = QStringLiteral("FFS file checksum marker is invalid");
                return false;
            }
        }
        const QString name = QStringLiteral("%1 (%2)").arg(guid, fileTypeName(type));
        if (active) {
            ++activeFileCount;
            const QStringList filePath = QStringList() << QStringLiteral("Files");
            appendEntry(resources, source, QStringLiteral("UEFI_FFS_FILE"), name,
                        filePath, offset, fileSize);
            if (!parseSections(source, offset + fileHeaderSize,
                    fileSize - fileHeaderSize, guid, type, resources, &info->error))
                return false;
        }
        const std::uint64_t next = alignTo(offset + fileSize, 8);
        if (next <= offset || next > header.length) {
            info->error = QStringLiteral("FFS file alignment exceeds the volume bounds");
            return false;
        }
        offset = next;
    }
    info->description = QStringLiteral("UEFI firmware volume (%1); %2 bytes; %3 active files")
        .arg(fileSystemName(header.fileSystemGuid)).arg(header.length).arg(activeFileCount);
    return true;
}

}  // namespace

bool UefiFirmwareVolumeModule::hasHeader(const QByteArray& data)
{
    Header header;
    if (data.size() < int(kMinimumHeaderSize) || !readHeader(data, &header) ||
        header.headerLength > std::uint64_t(data.size()))
        return false;
    return validateHeaderChecksum(data.left(header.headerLength));
}

ModulePtr UefiFirmwareVolumeModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr UefiFirmwareVolumeModule::open(const fs::ByteStorePtr& file,
                                          const QString& logicalName)
{
    auto module = peare::makeUnique<UefiFirmwareVolumeModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::UEFI_FIRMWARE_VOLUME;
    module->info_.description = QStringLiteral("UEFI firmware volume");
    parse(file, &module->info_, &module->resources_);
    if (!module->info_.error.isEmpty()) module->resources_.clear();
    return ModulePtr(std::move(module));
}

}  // namespace peare

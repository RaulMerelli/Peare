#include "ModuleFormat.h"
#include "../fs/NrgReader.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include "../fs/FloppyImage.h"
#include "../fs/CloopDisk.h"
#include "../fs/HdxDisk.h"
#include "../fs/NhdDisk.h"
#include "../fs/QFileByteStore.h"
#include "../fs/AmigaFsReader.h"
#include "../fs/AmigaSfsReader.h"
#include "../fs/Pfs3Reader.h"
#include "../fs/AmigaRdb.h"
#include "Ps2RomdirParser.h"
#include "DmsModule.h"
#include "MsiModule.h"
#include "MsgModule.h"
#include "AsarModule.h"
#include "ResourceForkModule.h"
#include "DotNetResourcesModule.h"
#include "AppleForkModule.h"
#include "MacBinaryModule.h"
#include "BinHexModule.h"
#include "QuakePakModule.h"
#include "NarcModule.h"
#include "UuencodeModule.h"
#include "YencModule.h"
#include "XxencodeModule.h"
#include "IhexModule.h"
#include "SrecModule.h"
#include "TiTxtModule.h"
#include "TekHexModule.h"
#include "Sbl1Module.h"
#include "ElfFirmwareModule.h"
#include "UefiFirmwareVolumeModule.h"
#include "Sims3PackModule.h"
#include "SymbianSisModule.h"
#include "VbkModule.h"
#include "LittleFsModule.h"
#include "SpiffsModule.h"
#include "Jffs2Module.h"
#include "ErofsModule.h"
#include "F2fsModule.h"
#include "Dc42Module.h"
#include "DartModule.h"
#include "TwoImgModule.h"
#include "MinixModule.h"
#include "ProDosModule.h"
#include "PascalModule.h"
#include "CpmModule.h"
#include "HfsModule.h"
#include "../fs/HfsPlusReader.h"
#include "MfsModule.h"
#include "AppleDosModule.h"
#include "AcornDfsModule.h"
#include "WatfordDfsModule.h"
#include "AdfsModule.h"
#include "RomFsModule.h"
#include "SysvBfsModule.h"
#include "BeFsModule.h"
#include "ReFsModule.h"
#include "Qnx4Module.h"
#include "Qnx6Module.h"
#include "JffsModule.h"
#include "Ascii85Module.h"
#include "BtoaModule.h"
#include "AsciiHexModule.h"
#include "Base64Module.h"
#include "Base32Module.h"
#include "Base16Module.h"
#include "QuotedPrintableModule.h"
#include "LhaModule.h"
#include "PeaModule.h"
#include "UnrealPakModule.h"
#include "ZpaqModule.h"
#include "../compression/Crc32.h"
#include "../fs/QFileByteStore.h"
#include "../fs/PartitionTable.h"
#include "../fs/UfsReader.h"
#include "../fs/AndroidSuperStore.h"
#include "../fs/TibxPageStore.h"

#include <cstring>
#include <limits>

namespace peare {
namespace {

bool isAceMainHeader(const QByteArray& data, int offset)
{
    if (offset < 0 || offset > data.size() - 4) return false;
    const unsigned char* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    const unsigned int size = unsigned(p[2]) | (unsigned(p[3]) << 8);
    if (size < 27 || size > 65535 || offset + 4 + int(size) > data.size()) return false;
    const unsigned char* body = p + 4;
    if (body[0] != 0 || body[3] != '*' || std::memcmp(body + 3, "**ACE**", 7) != 0)
        return false;
    const unsigned int stored = unsigned(p[0]) | (unsigned(p[1]) << 8);
    const unsigned int actual = ~compression::crc32(body, size) & 0xFFFFU;
    return stored == actual;
}

int findAceMainHeader(const QByteArray& data)
{
    const int limit = static_cast<int>(std::min<qint64>(data.size(), 1024 * 1024));
    for (int magic = 7; magic + 7 <= limit; ++magic) {
        if (std::memcmp(data.constData() + magic, "**ACE**", 7) == 0 &&
            isAceMainHeader(data, magic - 7))
            return magic - 7;
    }
    return -1;
}

const qint64 kOpticalMode2SectorSize = 2352;
const qint64 kOpticalMode2PayloadOffset = 24;

const qint64 kOpticalMode1PayloadOffset = 16;

bool hasRawPcFloppyExtension(const QString& fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    return suffix == QStringLiteral("img") || suffix == QStringLiteral("ima") ||
           suffix == QStringLiteral("vfd");
}

QString floppyDescription(const fs::FloppyGeometry& geometry)
{
    return QStringLiteral("Raw PC floppy disk image — %1; %2 cylinders × %3 × "
                          "%4 sectors/track × %5 bytes/sector")
        .arg(QString::fromStdString(geometry.nominalSize))
        .arg(geometry.cylinders)
        .arg(geometry.heads == 1 ? QStringLiteral("1 head")
                                 : QStringLiteral("%1 heads").arg(geometry.heads))
        .arg(geometry.sectorsPerTrack)
        .arg(geometry.bytesPerSector);
}

quint16 readLe16(const QByteArray &data, qsizetype offset)
{
    if (offset < 0 || offset + 2 > data.size()) {
        return 0;
    }
    const auto *p = reinterpret_cast<const unsigned char *>(data.constData() + offset);
    return quint16(p[0]) | (quint16(p[1]) << 8);
}

quint32 readLe32(const QByteArray &data, qsizetype offset)
{
    if (offset < 0 || offset + 4 > data.size()) {
        return 0;
    }
    const auto *p = reinterpret_cast<const unsigned char *>(data.constData() + offset);
    return quint32(p[0]) |
           (quint32(p[1]) << 8) |
           (quint32(p[2]) << 16) |
           (quint32(p[3]) << 24);
}

bool hasFatBpb(const QByteArray& data)
{
    if (data.size() < 512) return false;
    const auto* p = reinterpret_cast<const unsigned char*>(data.constData());
    if (p[510] != 0x55 || p[511] != 0xaa ||
        !((p[0] == 0xeb && p[2] == 0x90) || p[0] == 0xe9)) return false;
    const quint64 sector = readLe16(data, 11);
    const quint64 cluster = p[13];
    const quint64 reserved = readLe16(data, 14);
    const quint64 fats = p[16];
    const quint64 root = readLe16(data, 17);
    const quint64 total = readLe16(data, 19) ? readLe16(data, 19) : readLe32(data, 32);
    const quint64 fat16 = readLe16(data, 22);
    const quint64 fat = fat16 ? fat16 : readLe32(data, 36);
    if (sector < 512 || sector > 4096 || (sector & (sector - 1)) ||
        !cluster || cluster > 128 || (cluster & (cluster - 1)) ||
        !reserved || !fats || fats > 2 || !total || !fat) return false;
    const quint64 overhead = reserved + fats * fat + (root * 32 + sector - 1) / sector;
    if (overhead >= total) return false;
    const quint64 count = (total - overhead) / cluster;
    if (!count || count > 0x0fffffedU) return false;
    const bool fat32 = count >= 65525;
    if (fat32 ? (root != 0 || fat16 != 0 || readLe32(data, 44) < 2 ||
                 readLe32(data, 44) >= count + 2) : (!root || !fat16)) return false;
    const quint64 entries = count + 2;
    const quint64 required = count < 4085 ? (entries * 3 + 1) / 2 : entries * (fat32 ? 4 : 2);
    return fat * sector >= required;
}

bool isNsisSignature(const QByteArray& bytes)
{
    if (bytes.size() != 16) return false;
    const QByteArray magic = bytes.left(4);
    if (magic != QByteArray::fromHex("efbeadde") &&
        magic != QByteArray::fromHex("edbeadde")) return false;
    const QByteArray text = bytes.mid(4);
    return text == QByteArrayLiteral("NullsoftInst") ||
           text == QByteArray("nsisinstall\0", 12);
}

quint32 nsisHeaderOffset(const QByteArray& data)
{
    const qsizetype limit = qMin<qsizetype>(data.size() - 28, 64 * 1024 * 1024);
    for (qsizetype offset = 0; offset <= limit; offset += 512) {
        if (!isNsisSignature(data.mid(offset + 4, 16))) continue;
        const quint32 flags = readLe32(data, offset);
        const quint32 headerSize = readLe32(data, offset + 20);
        const quint32 archiveSize = readLe32(data, offset + 24);
        if ((flags & ~0x0fU) == 0 && headerSize >= 68 && archiveSize >= 28 &&
            archiveSize <= quint64(data.size() - offset)) return quint32(offset);
    }
    return std::numeric_limits<quint32>::max();
}

quint16 readBe16(const QByteArray& data, qsizetype offset)
{
    if (offset < 0 || offset + 2 > data.size()) return 0;
    const auto* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    return (quint16(p[0]) << 8) | quint16(p[1]);
}

quint32 readBe32(const QByteArray& data, qsizetype offset)
{
    if (offset < 0 || offset + 4 > data.size()) return 0;
    const auto* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) |
           (quint32(p[2]) << 8) | quint32(p[3]);
}

bool hasLzipHeader(const QByteArray& data)
{
    if (data.size() < 6 || data[0] != 'L' || data[1] != 'Z' ||
        data[2] != 'I' || data[3] != 'P' || uchar(data[4]) != 1)
        return false;
    const unsigned exponent = uchar(data[5]) & 0x1Fu;
    return exponent >= 12 && exponent <= 29;
}

bool hasTibxHeader(const QByteArray& data)
{
    return data.size() >= 12 && std::memcmp(data.constData(), "A\1\0\0", 4) == 0 &&
           std::memcmp(data.constData() + 8, "ARCH", 4) == 0;
}

bool hasTibLegacyHeader(const QByteArray& data)
{
    return data.size() >= 12 &&
           ((std::memcmp(data.constData(), "\xb4\x6e\x68\x44", 4) == 0 && readLe32(data, 8) != 0) ||
            std::memcmp(data.constData(), "\xc6\x36\x5c\x8f", 4) == 0 ||
            std::memcmp(data.constData(), "\xce\x24\xb9\xa2", 4) == 0);
}

bool isTibxContinuation(const QString& filePath)
{
    const QFileInfo info(filePath);
    const QRegularExpression pattern(QStringLiteral("^(.*)-(\\d{4,})$"));
    const QRegularExpressionMatch match = pattern.match(info.completeBaseName());
    if (!match.hasMatch()) return false;
    bool ok = false;
    if (!match.captured(2).toULongLong(&ok) || !ok) return false;
    const QString extension = info.suffix().isEmpty() ? QString() : QLatin1Char('.') + info.suffix();
    QFile first(info.absoluteDir().filePath(match.captured(1) + extension));
    if (!first.open(QIODevice::ReadOnly) || !hasTibxHeader(first.read(12))) return false;
    auto source = std::make_shared<fs::QFileByteStore>(filePath);
    fs::TibxPageStore pages(source);
    fs::TibxPageStore::Page page;
    return source->validate() && pages.readPage(0, &page, nullptr);
}

bool hasZstdHeader(const QByteArray& data)
{
    if (data.size() < 4) return false;
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.constData());
    if (bytes[0] == 0x28 && bytes[1] == 0xB5 && bytes[2] == 0x2F && bytes[3] == 0xFD)
        return true;
    return (bytes[0] & 0xF0u) == 0x50u && bytes[1] == 0x2A &&
        bytes[2] == 0x4D && bytes[3] == 0x18;
}

bool hasLz4Header(const QByteArray& data)
{
    if (data.size() < 4) return false;
    const quint32 magic = readLe32(data, 0);
    return magic == 0x184D2204u || magic == 0x184C2102u ||
           (magic & 0xFFFFFFF0u) == 0x184D2A50u;
}

bool hasCramFsHeader(const QByteArray& data)
{
    const qsizetype offsets[] = {0, 64, 512};
    for (qsizetype offset : offsets) {
        if (data.size() < offset + 32) continue;
        const auto* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
        const bool little = p[0] == 0x45 && p[1] == 0x3d && p[2] == 0xcd && p[3] == 0x28;
        const bool big = p[0] == 0x28 && p[1] == 0xcd && p[2] == 0x3d && p[3] == 0x45;
        if ((little || big) && std::memcmp(p + 16, "Compressed ROMFS", 16) == 0)
            return true;
    }
    return false;
}

bool hasArjHeader(const QByteArray& data)
{
    if (data.size() < 34 || uchar(data[0]) != 0x60 || uchar(data[1]) != 0xEA)
        return false;
    const quint16 blockSize = readLe16(data, 2);
    if (blockSize < 30 || blockSize > 2600 ||
        uchar(data[4]) < 30 || uchar(data[4]) > blockSize || uchar(data[10]) != 2 ||
        data.size() < 4 + blockSize + 4)
        return false;
    const auto* header = reinterpret_cast<const std::uint8_t*>(data.constData() + 4);
    return readLe32(data, 4 + blockSize) == compression::crc32(header, blockSize);
}

int findArjHeader(const QByteArray& data, int scanLimit)
{
    if (!data.startsWith("MZ")) return -1;
    const int limit = qMin(data.size(), scanLimit);
    for (int offset = 0; offset + 34 <= limit; ++offset) {
        if (uchar(data[offset]) != 0x60 || uchar(data[offset + 1]) != 0xEA) continue;
        const quint16 blockSize = readLe16(data, offset + 2);
        if (blockSize < 30 || blockSize > 2600 || offset + 4 + blockSize + 4 > data.size())
            continue;
        if (uchar(data[offset + 4]) < 30 || uchar(data[offset + 4]) > blockSize ||
            uchar(data[offset + 10]) != 2)
            continue;
        const auto* header = reinterpret_cast<const std::uint8_t*>(data.constData() + offset + 4);
        const quint32 storedCrc = readLe32(data, offset + 4 + blockSize);
        if (storedCrc == compression::crc32(header, blockSize)) return offset;
    }
    return -1;
}

bool looksLikeAdonisArmVectorWord(quint32 word)
{
    return (word & 0xFFFFF000U) == 0xE59FF000U ||
           (word & 0xFFFFF000U) == 0xE51FF000U;
}

bool isSiemensAdonisFlatHeader(const QByteArray& data)
{
    if (data.size() < 0x100) return false;
    for (int endian = 0; endian < 2; ++endian) {
        const bool be = endian != 0;
        int vectors = 0;
        for (int off = 0; off < 0x20; off += 4) {
            const quint32 word = be ? readBe32(data, off) : readLe32(data, off);
            if (looksLikeAdonisArmVectorWord(word)) ++vectors;
        }
        if (vectors < 5) continue;

        int pointers = 0;
        const qsizetype limit = qMin<qsizetype>(data.size(), 0x400);
        for (qsizetype off = 0; off + 4 <= limit; off += 4) {
            const quint32 value = be ? readBe32(data, off) : readLe32(data, off);
            if (value >= 0x20100000U && value < 0x28000000U) ++pointers;
        }
        if (pointers >= 4) return true;
    }
    return false;
}

quint64 readBe64(const QByteArray& data, qsizetype offset)
{
    if (offset < 0 || offset + 8 > data.size()) return 0;
    const auto* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    quint64 value = 0;
    for (int i = 0; i < 8; ++i) value = (value << 8) | quint64(p[i]);
    return value;
}

quint64 readLe64(const QByteArray& data, qsizetype offset)
{
    if (offset < 0 || offset + 8 > data.size()) return 0;
    const auto* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    quint64 value = 0;
    for (int i = 7; i >= 0; --i) value = (value << 8) | quint64(p[i]);
    return value;
}

bool hasPs3PupMagic(const QByteArray& data)
{
    return data.size() >= 8 &&
           std::memcmp(data.constData(), "SCEUF", 5) == 0 &&
           data.at(5) == '\0' && data.at(6) == '\0' && data.at(7) == '\0';
}

bool isPs3PupHeader(const QByteArray& data)
{
    if (data.size() < 0x30 || !hasPs3PupMagic(data))
        return false;
    const bool littleEndian = false;
    const quint64 segments = readBe64(data, 0x18);
    const quint64 headerLength = readBe64(data, 0x20);
    if (segments == 0 || segments > 4096 || segments > (std::numeric_limits<quint64>::max() - 0x50) / 0x40)
        return false;
    if (!littleEndian)
        return headerLength >= 0x50 + segments * 0x40;
    if (segments > (std::numeric_limits<quint64>::max() - 0xA0) / 0x60)
        return false;
    return headerLength >= 0xA0 + segments * 0x60;
}


bool isOs2EaList(const QByteArray& data)
{
    if (data.size() < 8 || readLe32(data, 0) != quint32(data.size())) return false;
    qsizetype pos = 4;
    int entries = 0;
    while (pos < data.size()) {
        if (pos + 4 > data.size()) return false;
        const quint8 nameLength = quint8(data.at(pos + 1));
        const quint16 valueLength = readLe16(data, pos + 2);
        const qsizetype valueOffset = pos + 4 + nameLength + 1;
        if (nameLength == 0 || valueOffset > data.size() ||
            data.at(pos + 4 + nameLength) != '\0' ||
            qsizetype(valueLength) > data.size() - valueOffset)
            return false;
        pos = valueOffset + valueLength;
        ++entries;
    }
    return entries > 0 && pos == data.size();
}

ModuleFormatInfo directOs2Executable(const QByteArray& data)
{
    if (data.size() >= 64 && readLe16(data, 0) == 0x454E) {
        const quint16 segments = readLe16(data, 0x1C);
        const quint16 segmentTable = readLe16(data, 0x22);
        if (segments <= 4096 && segmentTable >= 0x40 &&
            quint64(segmentTable) + quint64(segments) * 8 <= quint64(data.size()))
            return {ModuleFormat::NE, 0, QStringLiteral("New Executable (NE), stubless OS/2 image"), {}};
    }

    if (data.size() >= 0xAC) {
        const quint16 signature = readLe16(data, 0);
        if ((signature == 0x454C || signature == 0x584C) &&
            quint8(data.at(2)) == 0 && quint8(data.at(3)) == 0) {
            const quint32 pageSize = readLe32(data, 0x28);
            const quint32 objectTable = readLe32(data, 0x40);
            const quint32 objectCount = readLe32(data, 0x44);
            if (pageSize >= 512 && pageSize <= 65536 &&
                (pageSize & (pageSize - 1)) == 0 && objectCount <= 65536 &&
                objectTable >= 0xAC && objectTable < quint32(data.size())) {
                if (signature == 0x454C)
                    return {ModuleFormat::LE, 0, QStringLiteral("Linear Executable (LE), stubless OS/2 image"), {}};
                return {ModuleFormat::LX, 0, QStringLiteral("Linear Executable (LX), stubless OS/2 image"), {}};
            }
        }
    }
    return {};
}

bool isRawOpticalIsoDescriptor(const QByteArray& data, qint64 sectorSize,
                                   qint64 payloadOffset)
{
    const qint64 pos = 16 * sectorSize + payloadOffset + 1;
    return data.size() >= pos + 5 && std::memcmp(data.constData() + pos, "CD001", 5) == 0;
}

bool isRawOpticalUdfDescriptor(const QByteArray& data, qint64 sectorSize,
                               qint64 payloadOffset)
{
    for (int i = 0; i < 64; ++i) {
        const qint64 pos = (16 + i) * sectorSize + payloadOffset;
        if (pos + 6 > data.size()) break;
        const char* id = data.constData() + pos + 1;
        if (std::memcmp(id, "NSR02", 5) == 0 || std::memcmp(id, "NSR03", 5) == 0)
            return true;
        if (std::memcmp(id, "BEA01", 5) != 0 && std::memcmp(id, "BOOT2", 5) != 0 &&
            std::memcmp(id, "CD001", 5) != 0 && std::memcmp(id, "CDW02", 5) != 0 &&
            std::memcmp(id, "TEA01", 5) != 0)
            break;
    }
    return false;
}

bool isMode2IsoDescriptor(const QByteArray& data)
{
    return isRawOpticalIsoDescriptor(data, kOpticalMode2SectorSize,
                                     kOpticalMode2PayloadOffset);
}

bool isMode2UdfDescriptor(const QByteArray& data)
{
    return isRawOpticalUdfDescriptor(data, kOpticalMode2SectorSize,
                                     kOpticalMode2PayloadOffset);
}

bool looksPartitionedRawDisk(const QByteArray& data, qint64 totalSize)
{
    if (data.size() < 512 || data[510] != char(0x55) || data[511] != char(0xAA))
        return false;
    for (int i = 0; i < 4; ++i) {
        const qsizetype off = 0x1BE + i * 16;
        const quint8 type = quint8(*(data.constData() + off + 4));
        const quint32 startLba = readLe32(data, off + 8);
        const quint32 sectors = readLe32(data, off + 12);
        if (type == 0 || sectors == 0) continue;
        const qint64 start = qint64(startLba) * 512;
        const qint64 length = qint64(sectors) * 512;
        if (start >= 512 && length > 0 && start < totalSize && length <= totalSize - start)
            return true;
    }
    return false;
}

bool hasAuthoritativeOs2Layout(const QByteArray& data, qint64 totalSize)
{
    if (data.size() < 512 || totalSize < 512 ||
        data.at(510) != char(0x55) || data.at(511) != char(0xAA))
        return false;
    const qint64 diskSectors = totalSize / 512;
    for (int i = 0; i < 4; ++i) {
        const qsizetype off = 0x1BE + i * 16;
        const quint8 type = quint8(data.at(off + 4));
        if (type != 0x35 && type != 0x05 && type != 0x0F && type != 0x85)
            continue;
        const quint32 startLba = readLe32(data, off + 8);
        const quint32 sectors = readLe32(data, off + 12);
        if (startLba != 0 && sectors != 0 && qint64(startLba) < diskSectors)
            return true;
    }
    return false;
}

bool validJfsSuperblock(const QByteArray& sb)
{
    if (sb.size() < 24 || std::memcmp(sb.constData(), "JFS1", 4) != 0)
        return false;
    const quint32 version = readLe32(sb, 4);
    const quint32 blockSize = readLe32(sb, 16);
    const quint16 blockShift = readLe16(sb, 20);
    return (version == 1 || version == 2) && blockSize >= 512 && blockSize <= 4096 &&
           (blockSize & (blockSize - 1)) == 0 && blockShift >= 9 && blockShift <= 12 &&
           (quint32(1) << blockShift) == blockSize;
}

bool hasRecoverableJfsPartition(const QByteArray& data, qint64 totalSize)
{
    if (data.size() < 512 || totalSize < 0x8000 + 24) return false;
    for (int i = 0; i < 4; ++i) {
        const qsizetype entry = 0x1BE + i * 16;
        const quint8 type = quint8(data.at(entry + 4));
        const quint32 startLba = readLe32(data, entry + 8);
        const quint32 sectors = readLe32(data, entry + 12);
        if (type == 0 || startLba == 0 || sectors == 0) continue;
        const qint64 start = qint64(startLba) * 512;
        if (start <= 0 || start >= totalSize) continue;
        const qint64 offsets[] = {0x8000, 0xF000};
        for (qint64 off : offsets) {
            const qint64 absolute = start + off;
            if (absolute < start || absolute + 24 > totalSize || absolute + 24 > data.size())
                continue;
            if (validJfsSuperblock(data.mid(qsizetype(absolute), 24))) return true;
        }
    }
    return false;
}

bool hasRecoverableJfsPartition(QFile& file, const QByteArray& firstSector)
{
    if (firstSector.size() < 512 || file.size() < 0x8000 + 24) return false;
    for (int i = 0; i < 4; ++i) {
        const qsizetype entry = 0x1BE + i * 16;
        const quint8 type = quint8(firstSector.at(entry + 4));
        const quint32 startLba = readLe32(firstSector, entry + 8);
        const quint32 sectors = readLe32(firstSector, entry + 12);
        if (type == 0 || startLba == 0 || sectors == 0) continue;
        const qint64 start = qint64(startLba) * 512;
        if (start <= 0 || start >= file.size()) continue;
        const qint64 offsets[] = {0x8000, 0xF000};
        for (qint64 off : offsets) {
            const qint64 absolute = start + off;
            if (absolute < start || absolute + 24 > file.size()) continue;
            if (file.seek(absolute) && validJfsSuperblock(file.read(24))) {
                file.seek(0);
                return true;
            }
        }
    }
    file.seek(0);
    return false;
}


bool looksApplePartitionMap(const QByteArray& data)
{
    return data.size() >= 1024 && readBe16(data, 0) == 0x4552 &&
           readBe16(data, 512) == 0x504d;
}

bool looksLinuxRaidSuperblock(const QByteArray& data, qsizetype offset, quint32 expectedMinor)
{
    if (offset < 0 || offset + 512 > data.size()) return false;
    if (readLe32(data, offset) != 0xa92b4efcU) return false;
    if (expectedMinor == 9)
        return readLe32(data, offset + 4) == 0 && readLe32(data, offset + 8) == 9;
    return readLe32(data, offset + 4) == 1;
}

qint64 alignDown(qint64 value, qint64 alignment)
{
    if (value <= 0) return 0;
    return (value / alignment) * alignment;
}

bool isZipHeader(const QByteArray& data)
{
    return data.size() >= 4 &&
           (std::memcmp(data.constData(), "PK\003\004", 4) == 0 ||
            std::memcmp(data.constData(), "PK\005\006", 4) == 0 ||
            std::memcmp(data.constData(), "PK\007\010", 4) == 0);
}

bool isPlayReadyXapHeader(const QByteArray& data)
{
    if (data.size() < 0x20 || readLe32(data, 0) != 0x07455250U ||
        readLe32(data, 4) != 1 || readLe32(data, 8) != 0x20 ||
        readLe32(data, 12) != 0x20)
        return false;
    const quint32 drmLength = readLe32(data, 0x10);
    const quint32 payloadOffset = readLe32(data, 0x14);
    const quint32 encryptedLength = readLe32(data, 0x18);
    const quint32 clearLength = readLe32(data, 0x1c);
    return drmLength >= 32 && (drmLength & 1U) == 0 &&
           payloadOffset == 0x20U + drmLength && encryptedLength >= clearLength;
}

int b000ffSignatureLength(const QByteArray& data)
{
    if (data.size() >= 8 && std::memcmp(data.constData(), "B000FF\r\n", 8) == 0)
        return 8;
    if (data.size() >= 7 && std::memcmp(data.constData(), "B000FF\n", 7) == 0)
        return 7;
    // A few OEM tools omit the line terminator. Accept that form only when the
    // following image range is structurally plausible, to avoid claiming text.
    if (data.size() >= 14 && std::memcmp(data.constData(), "B000FF", 6) == 0) {
        const quint32 start = readLe32(data, 6);
        const quint32 length = readLe32(data, 10);
        if (start != 0 && length != 0) return 6;
    }
    return 0;
}

bool isB000ffHeader(const QByteArray& data)
{
    const int sig = b000ffSignatureLength(data);
    if (!sig || data.size() < sig + 8) return false;
    const quint32 start = readLe32(data, sig);
    const quint32 length = readLe32(data, sig + 4);
    return start != 0 && length != 0;
}

bool isSiemensFwfHeader(const QByteArray& data)
{
    return data.size() >= 2 && quint8(data.at(0)) == 0x03 &&
           quint8(data.at(1)) == 0xA1;
}

std::int64_t tarOctal(const char* p, int n)
{
    std::int64_t value = 0;
    for (int i = 0; i < n; ++i) {
        if (p[i] == 0 || p[i] == ' ') continue;
        if (p[i] < '0' || p[i] > '7') break;
        value = value * 8 + (p[i] - '0');
    }
    return value;
}

bool isTarHeader(const QByteArray& data)
{
    if (data.size() < 512) return false;
    bool zero = true;
    for (int i = 0; i < 512; ++i) {
        if (data.at(i) != 0) { zero = false; break; }
    }
    if (zero) return false;
    unsigned int sum = 0;
    for (int i = 0; i < 512; ++i)
        sum += (i >= 148 && i < 156) ? ' ' : uchar(data.at(i));
    const std::int64_t stored = tarOctal(data.constData() + 148, 8);
    if (stored <= 0 || stored != std::int64_t(sum)) return false;
    return data.at(0) != 0;
}

bool plausibleWindowsCeRomHdr(const QByteArray& data, qsizetype off, bool ce1)
{
    const qsizetype entrySize = ce1 ? 0x130 : 32;
    if (off < 0 || off + 84 + entrySize > data.size()) return false;
    const quint32 physFirst = readLe32(data, off + 8);
    const quint32 physLast = readLe32(data, off + 12);
    const quint32 modules = readLe32(data, off + 16);
    const quint32 files = readLe32(data, off + 48);
    if (physFirst < 0x80000000U || physFirst >= 0xC0000000U ||
        physLast <= physFirst || modules == 0 || modules > 4096 || files > 50000)
        return false;
    if (quint64(off) + 84 + quint64(modules) * entrySize > quint64(data.size())) return false;
    const qsizetype toc = off + 84;
    if (ce1) {
        const qsizetype name = toc + 0x10;
        bool terminated = false;
        bool nonempty = false;
        for (int i = 0; i < 260 && name + i < data.size(); ++i) {
            const uchar c = uchar(data.at(name + i));
            if (!c) { terminated = true; break; }
            if (c < 0x20 || c > 0x7e) return false;
            nonempty = true;
        }
        if (!terminated || !nonempty) return false;
        const quint32 ntVa = readLe32(data, toc + 0x124);
        return ntVa >= physFirst && quint64(ntVa - physFirst) + 4 <= quint64(data.size()) &&
               readLe32(data, qsizetype(ntVa - physFirst)) == 0x00004550U;
    }
    const quint32 nameVa = readLe32(data, toc + 16);
    const quint32 e32Va = readLe32(data, toc + 20);
    if (nameVa < physFirst || quint64(nameVa - physFirst) >= quint64(data.size()) ||
        e32Va < physFirst || quint64(e32Va - physFirst) + 2 > quint64(data.size())) return false;
    const qsizetype name = qsizetype(nameVa - physFirst);
    const quint16 objects = readLe16(data, qsizetype(e32Va - physFirst));
    return name >= 0 && name < data.size() && uchar(data.at(name)) >= 0x20 &&
           uchar(data.at(name)) <= 0x7e && objects > 0 && objects <= 96;
}


bool fileContainsImgfs(QFile& file)
{
    if (file.size() <= 0 || file.size() > 512LL * 1024LL * 1024LL) return false;
    static const char uuidBytes[16] = {
        char(0xF8), char(0xAC), char(0x2C), char(0x9D), char(0xE3), char(0xD4), char(0x2B), char(0x4D),
        char(0xBD), char(0x30), char(0x91), char(0x6E), char(0xD8), char(0x4F), char(0x31), char(0xDC)
    };
    const QByteArray uuid(uuidBytes, 16);
    const qint64 stride = 8LL * 1024LL * 1024LL;
    for (qint64 base = 0; base < file.size(); base += stride) {
        if (!file.seek(base)) break;
        const QByteArray chunk = file.read(qMin<qint64>(stride + 0x28, file.size() - base));
        int pos = chunk.indexOf(uuid);
        while (pos >= 0) {
            const qint64 absolute = base + pos;
            if ((absolute & 0xfff) == 0 && pos + 0x28 <= chunk.size() &&
                readLe32(chunk, pos + 0x1c) == 0x34) {
                const quint32 block = readLe32(chunk, pos + 0x24);
                if (block >= 0x200 && block <= 0x10000) return true;
            }
            pos = chunk.indexOf(uuid, pos + 1);
        }
    }
    return false;
}

bool hasWmstoreTable(const QByteArray& data)
{
    const QByteArray signature = QByteArrayLiteral("_wmstore");
    for (int wmstore = data.indexOf(signature); wmstore >= 0;
         wmstore = data.indexOf(signature, wmstore + 1)) {
        const int payload = wmstore - 0x200;
        if (payload >= 0 && payload + 0x408 <= data.size() &&
            std::memcmp(data.constData() + payload + 0x400, "_wmpart_", 8) == 0)
            return true;
    }
    return false;
}

bool hasSymbolFlashTable(const QByteArray& data)
{
    const qsizetype symbolTable = 0x80040;
    if (data.size() < symbolTable + 0x40 * 32) return false;
    unsigned named = 0;
    bool hasOsPartition = false;
    for (int i = 0; i < 32; ++i) {
        const qsizetype entry = symbolTable + i * 0x40;
        int length = 0;
        while (length < 0x20 && data.at(entry + length) != 0) {
            const unsigned char c = static_cast<unsigned char>(data.at(entry + length));
            if (c < 0x20 || c > 0x7e) { length = 0; break; }
            ++length;
        }
        if (!length || length == 0x20) continue;
        const quint32 start = readLe32(data, entry + 0x20);
        const quint32 blocks = readLe32(data, entry + 0x24);
        if (!(start & 0x8000U) || (start >> 16) || !blocks) continue;
        ++named;
        if (QByteArray(data.constData() + entry, length) == QByteArrayLiteral("Windows CE"))
            hasOsPartition = true;
    }
    return named >= 3 && hasOsPartition;
}

bool isWindowsCeRomHeader(const QByteArray& data)
{
    if (isB000ffHeader(data)) return true;
    if (data.size() >= 6 && std::memcmp(data.constData(), "NOSAJ\0", 6) == 0)
        return true;
    if (data.size() >= 16 && std::memcmp(data.constData(), "ARNOLDBOOTBLOCK\0", 16) == 0)
        return true;
    if (data.size() >= 5 && std::memcmp(data.constData(), "iPAQ ", 5) == 0)
        return true;
    if (hasWmstoreTable(data) || hasSymbolFlashTable(data)) return true;

    static const char imgfsUuid[16] = {
        char(0xF8), char(0xAC), char(0x2C), char(0x9D), char(0xE3), char(0xD4), char(0x2B), char(0x4D),
        char(0xBD), char(0x30), char(0x91), char(0x6E), char(0xD8), char(0x4F), char(0x31), char(0xDC)
    };
    int uuid = data.indexOf(QByteArray(imgfsUuid, 16));
    while (uuid >= 0) {
        if ((uuid & 0xfff) == 0 && uuid + 0x28 <= data.size() &&
            readLe32(data, uuid + 0x1c) == 0x34) {
            const quint32 block = readLe32(data, uuid + 0x24);
            if (block >= 0x200 && block <= 0x10000) return true;
        }
        uuid = data.indexOf(QByteArray(imgfsUuid, 16), uuid + 1);
    }

    // A normal DOS/PE executable may contain arbitrary ECEC bytes or values
    // resembling ROMHDR fields; it remains an executable, not a ROM archive.
    if (data.size() >= 2 && readLe16(data, 0) == 0x5a4d) return false;

    int pos = data.indexOf(QByteArrayLiteral("ECEC"));
    while (pos >= 0 && pos + 12 <= data.size()) {
        const quint32 ptoc = readLe32(data, pos + 4);
        if (ptoc >= 0x80000000U && ptoc < 0xC0000000U) return true;
        pos = data.indexOf(QByteArrayLiteral("ECEC"), pos + 4);
    }

    // Structural CE1/CE2 detection is a fallback for flat ROM dumps only.
    const auto* bytes = reinterpret_cast<const unsigned char*>(data.constData());
    for (qsizetype off = 0; off + 84 + 32 <= data.size(); off += 4) {
        if (bytes[off + 11] < 0x80 || bytes[off + 11] >= 0xC0 ||
            bytes[off + 19] != 0 || bytes[off + 50] != 0 || bytes[off + 51] != 0)
            continue;
        const quint32 physFirst = readLe32(data, off + 8);
        if (physFirst < 0x80000000U || physFirst >= 0xC0000000U ||
            readLe32(data, off + 12) <= physFirst) continue;
        const quint32 modules = readLe32(data, off + 16);
        if (modules == 0 || modules > 4096 || readLe32(data, off + 48) > 50000)
            continue;
        if (plausibleWindowsCeRomHdr(data, off, false) ||
            plausibleWindowsCeRomHdr(data, off, true)) return true;
    }
    return false;
}

ModuleFormatInfo detectOpticalBuffer(const QByteArray& data)
{
    if (data.size() >= 17 * kOpticalMode2SectorSize) {
        if (isRawOpticalUdfDescriptor(data, kOpticalMode2SectorSize,
                                      kOpticalMode1PayloadOffset))
            return {ModuleFormat::UDF, 0, QStringLiteral("UDF (raw Mode 1 optical image)"), {}};
        if (isRawOpticalIsoDescriptor(data, kOpticalMode2SectorSize,
                                      kOpticalMode1PayloadOffset))
            return {ModuleFormat::ISO9660, 0, QStringLiteral("ISO 9660 (raw Mode 1 optical image)"), {}};
        if (isMode2UdfDescriptor(data))
            return {ModuleFormat::UDF, 0, QStringLiteral("UDF (raw Mode 2 optical image)"), {}};
        if (isMode2IsoDescriptor(data))
            return {ModuleFormat::ISO9660, 0, QStringLiteral("ISO 9660 (raw Mode 2 optical image)"), {}};
    }

    // UDF volume recognition sequence, scanned from 0x8000 before ISO 9660.
    for (int i = 0; i < 64; ++i) {
        const qsizetype off = qsizetype(0x8000) + qsizetype(i) * 2048;
        if (off + 6 > data.size()) break;
        const char* id = data.constData() + off + 1;
        if (std::memcmp(id, "NSR02", 5) == 0 || std::memcmp(id, "NSR03", 5) == 0)
            return {ModuleFormat::UDF, 0, QStringLiteral("UDF (Universal Disk Format) image"), {}};
        if (std::memcmp(id, "BEA01", 5) != 0 && std::memcmp(id, "BOOT2", 5) != 0 &&
            std::memcmp(id, "CD001", 5) != 0 && std::memcmp(id, "CDW02", 5) != 0 &&
            std::memcmp(id, "TEA01", 5) != 0)
            break;
    }

    if (data.size() >= 0x8001 + 5 &&
        std::memcmp(data.constData() + 0x8001, "CD001", 5) == 0)
        return {ModuleFormat::ISO9660, 0, QStringLiteral("ISO 9660 image"), {}};

    return {};
}

QString decodeCueProbe(const QByteArray& data)
{
    if (data.startsWith("\xEF\xBB\xBF"))
        return QString::fromUtf8(data.constData() + 3, data.size() - 3);
    if (data.size() >= 2 && quint8(data[0]) == 0xff && quint8(data[1]) == 0xfe) {
        QVector<ushort> units((data.size() - 2) / 2);
        for (int i = 0; i < units.size(); ++i)
            units[i] = ushort(quint8(data[2 + i * 2])) |
                       (ushort(quint8(data[3 + i * 2])) << 8);
        return QString::fromUtf16(units.constData(), units.size());
    }
    if (data.size() >= 2 && quint8(data[0]) == 0xfe && quint8(data[1]) == 0xff) {
        QVector<ushort> units((data.size() - 2) / 2);
        for (int i = 0; i < units.size(); ++i)
            units[i] = (ushort(quint8(data[2 + i * 2])) << 8) |
                       ushort(quint8(data[3 + i * 2]));
        return QString::fromUtf16(units.constData(), units.size());
    }
    if (data.contains('\0')) return {};
    return QString::fromUtf8(data);
}

bool cueCommand(const QString& line, const QString& command)
{
    if (!line.startsWith(command, Qt::CaseInsensitive)) return false;
    return line.size() == command.size() || line.at(command.size()).isSpace();
}

bool isCueSheetDocument(const QByteArray& data)
{
    const QString text = decodeCueProbe(data);
    if (text.isEmpty()) return false;
    bool haveFile = false;
    bool haveTrack = false;
    bool haveIndex01 = false;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || cueCommand(line, QStringLiteral("REM"))) continue;
        if (cueCommand(line, QStringLiteral("FILE"))) {
            haveFile = line.contains(QStringLiteral("BINARY"), Qt::CaseInsensitive);
            continue;
        }
        if (haveFile && cueCommand(line, QStringLiteral("TRACK"))) {
            const QString upper = line.toUpper();
            haveTrack = upper.contains(QStringLiteral("AUDIO")) ||
                        upper.contains(QStringLiteral("CDG")) ||
                        upper.contains(QStringLiteral("MODE1/")) ||
                        upper.contains(QStringLiteral("MODE2/")) ||
                        upper.contains(QStringLiteral("CDI/"));
            continue;
        }
        if (haveTrack && cueCommand(line, QStringLiteral("INDEX"))) {
            const QString simplified = line.simplified();
            if (simplified.startsWith(QStringLiteral("INDEX 01 "), Qt::CaseInsensitive))
                haveIndex01 = true;
        }
    }
    return haveFile && haveTrack && haveIndex01;
}

QString matchingCueBesideBin(const QString& binPath)
{
    const QFileInfo bin(binPath);
    QDir dir = bin.dir();
    const QFileInfoList candidates = dir.entryInfoList(QDir::Files | QDir::Readable);
    for (const QFileInfo& cue : candidates) {
        if (cue.suffix().compare(QStringLiteral("cue"), Qt::CaseInsensitive) != 0 ||
            cue.completeBaseName().compare(bin.completeBaseName(), Qt::CaseInsensitive) != 0)
            continue;
        QFile file(cue.absoluteFilePath());
        if (!file.open(QIODevice::ReadOnly) || file.size() > 16 * 1024 * 1024) continue;
        if (isCueSheetDocument(file.readAll())) return cue.absoluteFilePath();
    }
    return {};
}

bool isResxDocument(const QByteArray& data)
{
    QXmlStreamReader xml(data);
    xml.setEntityExpansionLimit(1024);
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("root"))
        return false;

    while (xml.readNextStartElement()) {
        if (xml.name() != QLatin1String("resheader")) {
            xml.skipCurrentElement();
            continue;
        }
        const QString name = xml.attributes().value(QLatin1String("name")).toString();
        QString value;
        while (xml.readNextStartElement()) {
            if (xml.name() == QLatin1String("value"))
                value = xml.readElementText(QXmlStreamReader::IncludeChildElements);
            else
                xml.skipCurrentElement();
        }
        if (name.compare(QStringLiteral("resmimetype"), Qt::CaseInsensitive) == 0 &&
            value.trimmed().compare(QStringLiteral("text/microsoft-resx"), Qt::CaseInsensitive) == 0)
            return true;
    }
    return false;
}

} // namespace

ModuleFormatInfo ModuleFormatDetector::detectFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return {ModuleFormat::Unknown, 0, {}, file.errorString()};
    }
    if (file.size() >= 512) {
        char footer[4];
        if (file.seek(file.size() - 512) && file.read(footer, sizeof(footer)) == sizeof(footer) &&
            std::memcmp(footer, "koly", sizeof(footer)) == 0) {
            file.seek(0);
            return {ModuleFormat::DMG, 0, QStringLiteral("Apple UDIF disk image (DMG)"), {}};
        }
        file.seek(0);
    }
    if (file.peek(2) == QByteArrayLiteral("MZ")) {
        const QByteArray executablePrefix = file.read(16 * 1024 * 1024);
        const int arjOffset = findArjHeader(executablePrefix, 16 * 1024 * 1024);
        if (arjOffset >= 0)
            return {ModuleFormat::ARJ, quint32(arjOffset),
                    QStringLiteral("ARJ self-extracting archive"), {}};
        file.seek(0);
    }
    if (fs::hasNrgFooter(*std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::NRG, 0, QStringLiteral("Nero optical disc image"), {}};
    if (DmsModule::hasPrefix(file.peek(56)))
        return {ModuleFormat::AMIGA_DMS, 0, QStringLiteral("Amiga DiskMasher archive"), {}};
    if (fs::isCloopDisk(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::CLOOP, 0, QStringLiteral("Compressed loop disk image"), {}};
    const QByteArray flashPrefix = file.peek(16);
    if (fs::hasNhdPrefix(reinterpret_cast<const std::uint8_t*>(flashPrefix.constData()),
                         std::size_t(flashPrefix.size())))
        return {ModuleFormat::NHD, 0, QStringLiteral("T98-Next NHD disk image"), {}};
    if (fs::hasHdxPrefix(reinterpret_cast<const std::uint8_t*>(flashPrefix.constData()),
                         std::size_t(flashPrefix.size())))
        return {ModuleFormat::HDX, 0, QStringLiteral("86Box HDX disk image"), {}};
    if (flashPrefix.startsWith("sprs"))
        return {ModuleFormat::SPARSEIMAGE, 0, QStringLiteral("Apple sparseimage disk image"), {}};
    if (Qnx6Module::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::QNX6, 0, QStringLiteral("QNX 6 volume"), {}};
    if (Qnx4Module::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::QNX4, 0, QStringLiteral("QNX 4 volume"), {}};
    if (SysvBfsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::SYSV_BFS, 0, QStringLiteral("System V BFS volume"), {}};
    if (BeFsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::BEFS, 0, QStringLiteral("BeOS Be File System volume"), {}};
    if (ReFsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::REFS, 0, QStringLiteral("Microsoft ReFS volume"), {}};
    if (RomFsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::ROMFS, 0, QStringLiteral("ROMFS volume"), {}};
    if (MinixModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::MINIX, 0, QStringLiteral("MINIX volume"), {}};
    if (ProDosModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::PRODOS, 0, QStringLiteral("ProDOS volume"), {}};
    if (PascalModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::PASCAL, 0, QStringLiteral("Apple Pascal volume"), {}};
    if (AppleDosModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::APPLE_DOS, 0, QStringLiteral("Apple DOS volume"), {}};
    if (WatfordDfsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::WATFORD_DFS, 0, QStringLiteral("Watford DFS volume"), {}};
    if (AcornDfsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::ACORN_DFS, 0, QStringLiteral("Acorn DFS volume"), {}};
    if (AdfsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::ADFS, 0, QStringLiteral("Acorn ADFS volume"), {}};
    if (CpmModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::CPM, 0, QStringLiteral("Apple II CP/M volume"), {}};
    if (fs::HfsPlusReader::wrappedVolume(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::HFSPLUS, 0, QStringLiteral("HFS+ volume in HFS wrapper"), {}};
    if (HfsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::HFS, 0, QStringLiteral("Macintosh HFS volume"), {}};
    if (MfsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::MFS, 0, QStringLiteral("Macintosh MFS volume"), {}};
    if (ErofsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::Erofs, 0, QStringLiteral("EROFS volume"), {}};
    if (F2fsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::F2FS, 0, QStringLiteral("F2FS volume"), {}};
    if (Dc42Module::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::DC42, 0, QStringLiteral("Apple Disk Copy 4.2"), {}};
    if (DartModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::DART, 0, QStringLiteral("Apple DART disk image"), {}};
    if (TwoImgModule::hasPrefix(file.peek(48)))
        return {ModuleFormat::TWOIMG, 0, QStringLiteral("Apple II 2IMG disk image"), {}};
    if (JffsModule::hasPrefix(file.peek(60)) ||
        (flashPrefix.size() == 12 && quint8(flashPrefix[0]) == 0xff &&
         quint8(flashPrefix[1]) == 0xff && quint8(flashPrefix[2]) == 0xff &&
         quint8(flashPrefix[3]) == 0xff &&
         JffsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath))))
        return {ModuleFormat::JFFS, 0, QStringLiteral("JFFS volume"), {}};
    if (Jffs2Module::hasPrefix(flashPrefix) ||
        (flashPrefix.size() == 12 && quint8(flashPrefix[0]) == 0xff &&
         quint8(flashPrefix[1]) == 0xff && quint8(flashPrefix[2]) == 0xff &&
         quint8(flashPrefix[3]) == 0xff &&
         Jffs2Module::hasHeader(std::make_shared<fs::QFileByteStore>(filePath))))
        return {ModuleFormat::JFFS2, 0, QStringLiteral("JFFS2 volume"), {}};
    if (LittleFsModule::hasHeader(file.peek(307)) || LittleFsModule::hasFileHeader(file))
        return {ModuleFormat::LITTLEFS, 0, QStringLiteral("LittleFS volume"), {}};
    if (SpiffsModule::hasHeader(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::SPIFFS, 0, QStringLiteral("SPIFFS volume"), {}};
    if (UefiFirmwareVolumeModule::hasHeader(file.peek(4096)))
        return {ModuleFormat::UEFI_FIRMWARE_VOLUME, 0, QStringLiteral("UEFI firmware volume"), {}};
    if (SymbianSisModule::hasHeader(file.peek(16)))
        return {ModuleFormat::SYMBIAN_SIS, 0, QStringLiteral("Symbian installation package"), {}};
    if (VbkModule::hasHeader(file.peek(0x110)))
        return {ModuleFormat::VEEAM_VBK, 0, QStringLiteral("Veeam full backup (VBK)"), {}};
    if (Sims3PackModule::hasHeader(file.peek(17)))
        return {ModuleFormat::SIMS3PACK, 0, QStringLiteral("The Sims 3 package"), {}};
    if (ElfFirmwareModule::hasHeader(file.peek(64)))
        return {ModuleFormat::ELF_FIRMWARE, 0, QStringLiteral("ELF firmware image"), {}};
    if (Sbl1Module::hasHeader(file.peek(80)))
        return {ModuleFormat::SBL1, 0, QStringLiteral("Qualcomm SBL1 boot image"), {}};
    if (PeaModule::hasHeader(file.peek(10)))
        return {ModuleFormat::PEA, 0, QStringLiteral("PEA archive"), {}};
    if (file.peek(4) == QByteArray::fromHex("42480507"))
        return {ModuleFormat::BLAKHOLE, 0, QStringLiteral("BlakHole archive"), {}};
    if (file.peek(4) == QByteArrayLiteral("IsZ!"))
        return {ModuleFormat::ISZ, 0, QStringLiteral("UltraISO compressed ISO image"), {}};
    const QByteArray csoMagic = file.peek(4);
    if (csoMagic == QByteArrayLiteral("CISO") || csoMagic == QByteArrayLiteral("ZISO"))
        return {csoMagic == QByteArrayLiteral("ZISO") ? ModuleFormat::ZSO : ModuleFormat::CSO,
                0, QStringLiteral("Compressed ISO image"), {}};
    if (csoMagic == QByteArray("DAX\0", 4))
        return {ModuleFormat::DAX, 0, QStringLiteral("DAX compressed ISO image"), {}};
    if (file.peek(3) == QByteArrayLiteral("DAA"))
        return {ModuleFormat::DAA, 0, QStringLiteral("PowerISO Direct Access Archive"), {}};
    if (ZpaqModule::hasHeader(file.peek(20), file.size()))
        return {ModuleFormat::ZPAQ, 0, QStringLiteral("ZPAQ archive"), {}};
    const QByteArray alzHeader = file.peek(8);
    if (alzHeader.size() == 8 && alzHeader.startsWith(QByteArrayLiteral("ALZ\x01")) &&
        alzHeader.at(7) == 0)
        return {ModuleFormat::ALZ, 0, QStringLiteral("ALZ archive"), {}};
    if (file.peek(4) == QByteArrayLiteral("EGGA"))
        return {ModuleFormat::EGG, 0, QStringLiteral("EGG archive"), {}};
    const int aceHeader = findAceMainHeader(file.peek(1024 * 1024));
    if (aceHeader >= 0)
        return {ModuleFormat::ACE, quint32(aceHeader), QStringLiteral("ACE archive"), {}};
    const fs::ByteStorePtr pakStore = std::make_shared<fs::QFileByteStore>(filePath);
    if (pakStore->validate() && UnrealPakModule::hasFooter(*pakStore))
        return {ModuleFormat::UNREAL_PAK, 0, QStringLiteral("Unreal Engine PAK archive"), {}};
    if (file.peek(4) == QByteArrayLiteral("PACK"))
        return {ModuleFormat::QUAKE_PAK, 0, QStringLiteral("Quake PAK archive"), {}};
    if (file.peek(4) == QByteArrayLiteral("NARC"))
        return {ModuleFormat::NARC, 0, QStringLiteral("Nintendo DS NARC archive"), {}};
    if (isTibxContinuation(filePath))
        return {ModuleFormat::TIBX, 0, QStringLiteral("Acronis TIBX backup"), {}};
    if (hasTibLegacyHeader(file.peek(12)))
        return {ModuleFormat::TIB, 0, QStringLiteral("Acronis TIB backup"), {}};
    if (fs::AmigaSfsReader::detectBlockSize(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::AMIGA_VOLUME, 0, QStringLiteral("Amiga SmartFilesystem volume"), {}};
    if (fs::Pfs3Reader::detectSectorSize(std::make_shared<fs::QFileByteStore>(filePath)))
        return {ModuleFormat::AMIGA_VOLUME, 0, QStringLiteral("Amiga PFS3 volume"), {}};
    const QByteArray vmdkPrefix = file.peek(64);
    if (vmdkPrefix.startsWith("KDMV") || vmdkPrefix.startsWith("# Disk DescriptorFile"))
        return {ModuleFormat::VMDK, 0, QStringLiteral("VMware Virtual Disk (VMDK)"), {}};
    char amigaBoot[12];
    if (file.read(amigaBoot, sizeof(amigaBoot)) == sizeof(amigaBoot) &&
        std::memcmp(amigaBoot, "DOS", 3) == 0 &&
        (static_cast<unsigned char>(amigaBoot[3]) & 0xF8) == 0 &&
        file.size() >= 2048 && file.size() % 512 == 0) {
        file.seek(0);
        if (file.size() == 901120 || file.size() == 1802240)
            return {ModuleFormat::FLOPPY_IMAGE, 0, QStringLiteral("Amiga ADF floppy image"), {}};
        if (fs::AmigaFsReader::detectBlockSize(std::make_shared<fs::QFileByteStore>(filePath)))
            return {ModuleFormat::AMIGA_VOLUME, 0, QStringLiteral("Amiga DOS volume"), {}};
    }
    file.seek(0);
    if (AppleForkModule::hasHeader(file.peek(26)))
        return {ModuleFormat::APPLE_SINGLE, 0, QStringLiteral("AppleSingle file"), {}};
    if (AppleForkModule::hasDoubleHeader(file.peek(26)))
        return {ModuleFormat::APPLE_DOUBLE, 0, QStringLiteral("AppleDouble header file"), {}};
    file.seek(0);
    if (MacBinaryModule::hasHeader(file.peek(128), file.size()))
        return {ModuleFormat::MAC_BINARY, 0, QStringLiteral("MacBinary file"), {}};
    file.seek(0);
    if (BinHexModule::hasHeader(file.peek(4096)))
        return {ModuleFormat::BINHEX, 0, QStringLiteral("BinHex 4.0 file"), {}};

    const QByteArray xnbHeader = file.read(10);
    if (xnbHeader.startsWith("XDBF"))
        return {ModuleFormat::XDBF, 0, QStringLiteral("Xbox 360 Database (XDBF/GPD)"), {}};
    if (xnbHeader.startsWith("NUP\x01"))
        return {ModuleFormat::NUP, 0, QStringLiteral("Nintendo Switch NUP container"), {}};
    if (xnbHeader.startsWith("DXBC"))
        return {ModuleFormat::DXBC, 0, QStringLiteral("DirectX Shader Container"), {}};
    if (xnbHeader.size() == 10 && xnbHeader.startsWith("XNB") &&
        (uchar(xnbHeader[4]) == 4 || uchar(xnbHeader[4]) == 5) &&
        (uchar(xnbHeader[5]) & ~0xc1u) == 0 &&
        (uchar(xnbHeader[5]) & 0xc0u) != 0xc0u &&
        readLe32(xnbHeader, 6) == quint64(file.size()))
        return {ModuleFormat::XNB, 0, QStringLiteral("XNA / MonoGame compiled content"), {}};
    file.seek(0);
    char sparseMagic[4];
    if (file.read(sparseMagic, sizeof(sparseMagic)) == sizeof(sparseMagic) &&
        static_cast<unsigned char>(sparseMagic[0]) == 0x3a &&
        static_cast<unsigned char>(sparseMagic[1]) == 0xff &&
        static_cast<unsigned char>(sparseMagic[2]) == 0x26 &&
        static_cast<unsigned char>(sparseMagic[3]) == 0xed) {
        file.seek(0);
        return {ModuleFormat::ANDROID_SPARSE, 0,
                QStringLiteral("Android sparse disk image"), {}};
    }
    file.seek(0);
    const fs::ByteStorePtr ufsStore = std::make_shared<fs::QFileByteStore>(filePath);
    if (fs::AndroidSuperStore::detect(ufsStore))
        return {ModuleFormat::ANDROID_SUPER, 0,
                QStringLiteral("Android dynamic-partition super image"), {}};
    if (fs::UfsReader::detect(*ufsStore))
        return {ModuleFormat::UFS, 0, QStringLiteral("Unix File System (UFS)"), {}};
    if (file.read(4) == QByteArrayLiteral("ITSF")) {
        file.seek(0);
        return {ModuleFormat::CHM, 0, QStringLiteral("Microsoft Compiled HTML Help (CHM)"), {}};
    }
    file.seek(0);
    if (hasCramFsHeader(file.read(544))) {
        file.seek(0);
        return {ModuleFormat::CRAMFS, 0, QStringLiteral("CramFS image"), {}};
    }
    file.seek(0);
    const QByteArray rarPrefix = file.read(1024 * 1024 + 8);
    if (rarPrefix.size() >= 4 && std::memcmp(rarPrefix.constData(), "\xED\xAB\xEE\xDB", 4) == 0)
        return {ModuleFormat::RPM, 0, QStringLiteral("RPM package"), {}};
    if (rarPrefix.startsWith("xar!"))
        return {ModuleFormat::XAR, 0, QStringLiteral("XAR archive"), {}};
    if (hasArjHeader(rarPrefix))
        return {ModuleFormat::ARJ, 0, QStringLiteral("ARJ archive"), {}};
    const ModuleFormatInfo optical = detectOpticalBuffer(rarPrefix);
    if (optical.format != ModuleFormat::Unknown)
        return optical;
    const QByteArray rar5Marker("Rar!\x1a\x07\x01\x00", 8);
    const qsizetype rar5Offset = rarPrefix.indexOf(rar5Marker);
    if (rar5Offset >= 0)
        return {ModuleFormat::RAR5, quint32(rar5Offset), QStringLiteral("RAR5 archive"), {}};
    const QByteArray rar4Marker("Rar!\x1a\x07\x00", 7);
    const qsizetype rarOffset = rarPrefix.indexOf(rar4Marker);
    if (rarOffset >= 0)
        return {ModuleFormat::RAR4, quint32(rarOffset), QStringLiteral("RAR4 archive"), {}};
    file.seek(0);

    const QByteArray wpiHead = file.read(4);
    file.seek(0);
    if (wpiHead.size() == 4 && static_cast<unsigned char>(wpiHead[0]) == 0x77 &&
        static_cast<unsigned char>(wpiHead[1]) == 0x04 &&
        static_cast<unsigned char>(wpiHead[2]) == 0x02 &&
        static_cast<unsigned char>(wpiHead[3]) == 0xBE)
        return {ModuleFormat::WPI, 0, QStringLiteral("OS/2 WarpIN package"), {}};

    const QByteArray sevenZipHead = file.read(6);
    file.seek(0);
    if (sevenZipHead.size() == 6 && sevenZipHead[0] == '7' && sevenZipHead[1] == 'z' &&
        static_cast<unsigned char>(sevenZipHead[2]) == 0xBC &&
        static_cast<unsigned char>(sevenZipHead[3]) == 0xAF &&
        sevenZipHead[4] == '\'' && static_cast<unsigned char>(sevenZipHead[5]) == 0x1C)
        return {ModuleFormat::SEVEN_ZIP, 0, QStringLiteral("7-Zip archive"), {}};

    const QByteArray lzipHead = file.read(6);
    file.seek(0);
    if (hasLzipHeader(lzipHead))
        return {ModuleFormat::LZIP, 0, QStringLiteral("Lzip compressed stream"), {}};

    const QByteArray zstdHead = file.read(4);
    file.seek(0);
    if (hasZstdHeader(zstdHead))
        return {ModuleFormat::ZSTD, 0, QStringLiteral("Zstandard compressed stream"), {}};

    const QByteArray lz4Head = file.read(4);
    file.seek(0);
    if (hasLz4Header(lz4Head))
        return {ModuleFormat::LZ4, 0, QStringLiteral("LZ4 compressed stream"), {}};

    const QByteArray gzipHead = file.read(3);
    file.seek(0);
    if (gzipHead.size() == 3 && uchar(gzipHead.at(0)) == 0x1F &&
        uchar(gzipHead.at(1)) == 0x8B && uchar(gzipHead.at(2)) == 8)
        return {ModuleFormat::GZIP, 0, QStringLiteral("GZIP compressed stream"), {}};

    const QByteArray bzip2Head = file.read(4);
    file.seek(0);
    if (bzip2Head.size() == 4 && bzip2Head.startsWith("BZh") &&
        bzip2Head.at(3) >= '1' && bzip2Head.at(3) <= '9')
        return {ModuleFormat::BZIP2, 0, QStringLiteral("BZIP2 compressed stream"), {}};

    file.seek(0);
    const QByteArray xzHead = file.read(6);
    file.seek(0);
    if (xzHead.size() == 6 && std::memcmp(xzHead.constData(), "\xFD" "7zXZ\0", 6) == 0)
        return {ModuleFormat::XZ, 0, QStringLiteral("XZ compressed stream"), {}};

    const QByteArray arHead = file.read(8);
    file.seek(0);
    if (arHead == QByteArray("!<arch>\n", 8))
        return {ModuleFormat::AR, 0, QStringLiteral("Unix ar archive"), {}};

    const QByteArray cpioHead = file.read(6);
    file.seek(0);
    if (cpioHead == "070701" || cpioHead == "070702" || cpioHead == "070707" ||
        cpioHead == "070727" || cpioHead.startsWith(QByteArray::fromHex("c771")) ||
        cpioHead.startsWith(QByteArray::fromHex("71c7")))
        return {ModuleFormat::CPIO, 0, QStringLiteral("CPIO archive"), {}};

    const QByteArray compressHead = file.read(3);
    file.seek(0);
    if (compressHead.size() == 3 && uchar(compressHead.at(0)) == 0x1f &&
        uchar(compressHead.at(1)) == 0x9d)
        return {ModuleFormat::UNIX_COMPRESS, 0, QStringLiteral("Unix compress (.Z) stream"), {}};

    const QByteArray zipHead = file.read(4);
    file.seek(0);
    if (isZipHeader(zipHead)) {
        if (QFileInfo(filePath).suffix().compare(QStringLiteral("imz"), Qt::CaseInsensitive) == 0)
            return {ModuleFormat::FLOPPY_IMAGE, 0,
                    QStringLiteral("WinImage compressed floppy image"), {}};
        const ModuleFormat named = zipPackageFormatForName(filePath);
        if (named == ModuleFormat::APPX || named == ModuleFormat::MSIX ||
            named == ModuleFormat::APPXBUNDLE || named == ModuleFormat::XAP)
            return {named, 0, formatName(named), {}};
        if (named == ModuleFormat::ANDROID_APK)
            return {named, 0, formatName(named), {}};
        return {ModuleFormat::ZIP, 0, QStringLiteral("ZIP archive"), {}};
    }

    file.seek(0);
    const QByteArray textEncodedHeader = file.read(64 * 1024);
    if (XxencodeModule::hasHeader(textEncodedHeader) ||
        ((QFileInfo(filePath).suffix().compare(QStringLiteral("xxe"), Qt::CaseInsensitive) == 0 ||
          QFileInfo(filePath).suffix().compare(QStringLiteral("xx"), Qt::CaseInsensitive) == 0) &&
         XxencodeModule::hasHeader(textEncodedHeader, false)))
        return {ModuleFormat::XXE, 0, QStringLiteral("XXencoded file"), {}};
    if (UuencodeModule::hasHeader(textEncodedHeader))
        return {ModuleFormat::UUE, 0, QStringLiteral("UUencoded file"), {}};
    if (Ascii85Module::hasHeader(textEncodedHeader))
        return {ModuleFormat::ASCII85, 0, QStringLiteral("Adobe ASCII85 encoded data"), {}};
    if (BtoaModule::hasHeader(textEncodedHeader))
        return {ModuleFormat::BTOA, 0, QStringLiteral("btoa encoded data"), {}};
    if (YencModule::hasHeader(textEncodedHeader))
        return {ModuleFormat::YENC, 0, QStringLiteral("yEnc encoded data"), {}};

    file.seek(0);
    if (IhexModule::hasHeader(file.read(64 * 1024)))
        return {ModuleFormat::INTEL_HEX, 0, QStringLiteral("Intel HEX firmware"), {}};
    file.seek(0);
    if (SrecModule::hasHeader(file.read(64 * 1024)))
        return {ModuleFormat::MOTOROLA_SREC, 0, QStringLiteral("Motorola S-Record firmware"), {}};
    file.seek(0);
    if (TiTxtModule::hasHeader(file.read(64 * 1024)))
        return {ModuleFormat::TI_TXT, 0, QStringLiteral("TI-TXT firmware"), {}};
    file.seek(0);
    if (TekHexModule::hasHeader(file.read(64 * 1024)))
        return {ModuleFormat::TEKTRONIX_HEX, 0,
                QStringLiteral("Tektronix Extended HEX firmware"), {}};

    file.seek(0);
    if (LhaModule::hasHeader(file.read(256 * 1024 + 512)))
        return {ModuleFormat::LHA, 0, QStringLiteral("LHA / LZH archive"), {}};

    if (file.size() <= 128 * 1024 * 1024) {
        file.seek(0);
        const QByteArray prefix = file.read(16);
        if (ResourceForkModule::hasCandidateHeader(prefix, quint64(file.size()))) {
            file.seek(0);
            if (ResourceForkModule::hasHeader(file.readAll()))
                return {ModuleFormat::MAC_RESOURCE_FORK, 0,
                        QStringLiteral("Apple resource fork"), {}};
        }
    }

    // A same-basename CUE is authoritative for a .bin image: it carries track
    // boundaries and sector modes that cannot be inferred reliably from BIN
    // bytes alone.
    if (QFileInfo(filePath).suffix().compare(QStringLiteral("bin"), Qt::CaseInsensitive) == 0 &&
        !matchingCueBesideBin(filePath).isEmpty())
        return {ModuleFormat::CUE_BIN, 0, QStringLiteral("CDRWIN BIN/CUE optical image"), {}};

    // ASAR has strong Chromium Pickle framing. Recognise it before the
    // broad firmware/optical probes below: a large JSON header may otherwise
    // accidentally contain bytes that look like one of those embedded formats.
    if (file.size() >= 17) {
        const QByteArray asarHead = file.read(qMin<qint64>(file.size(), 512));
        file.seek(0);
        if (AsarModule::isHeader(asarHead))
            return {ModuleFormat::ASAR, 0, QStringLiteral("Electron ASAR archive"), {}};
    }

    const QString sourceSuffix = QFileInfo(filePath).suffix().toLower();
    if (sourceSuffix == QStringLiteral("mds")) {
        const QByteArray mdsHead = file.read(16); file.seek(0);
        if (mdsHead == QByteArray("MEDIA DESCRIPTOR", 16))
            return {ModuleFormat::MDF_MDS, 0, QStringLiteral("Alcohol/DAEMON MDF/MDS optical image"), {}};
    }
    if (sourceSuffix == QStringLiteral("mdf"))
        return {ModuleFormat::MDF_MDS, 0, QStringLiteral("Alcohol/DAEMON MDF optical image"), {}};

    if (file.size() >= 64) {
        const QByteArray ph = file.read(64); file.seek(0);
        if (ph.startsWith("WithoutFreeSpace") || ph.startsWith("WithouFreSpacExt"))
            return {ModuleFormat::PARALLELS_HDD, 0, QStringLiteral("Parallels expandable hard disk image"), {}};
    }

    if (file.size() >= 8) {
        const QByteArray oleHead = file.read(8); file.seek(0);
        if (MsiModule::hasCompoundMagic(oleHead)) {
            if (MsgModule::isOutlookMessageFile(filePath))
                return {ModuleFormat::MSG, 0, QStringLiteral("Microsoft Outlook MSG message"), {}};
            if (MsiModule::hasInstallerExtension(filePath))
                return {ModuleFormat::MSI, 0, QStringLiteral("Windows Installer database"), {}};
        }
    }

    // Microsoft Full Flash Update: the security header starts at byte zero and
    // carries the 12-byte "SignedImage " signature at offset four.
    if (file.size() >= 16) {
        char signature[12];
        if (file.seek(4) && file.read(signature, 12) == 12 &&
            std::memcmp(signature, "SignedImage ", 12) == 0) {
            file.seek(0);
            return {ModuleFormat::FFU, 0, QStringLiteral("Microsoft Full Flash Update (FFU)"), {}};
        }
        file.seek(0);
    }

    if (file.size() >= 52) {
        const QByteArray mtfHead = file.read(52); file.seek(0);
        if (mtfHead.startsWith("TAPE") && readLe64(mtfHead, 20) == 0)
            return {ModuleFormat::MTF, 0, QStringLiteral("Microsoft Tape Format / NTBackup BKF"), {}};
    }

    if (file.size() >= 12) {
        const QByteArray wadHead = file.read(12); file.seek(0);
        if (wadHead.startsWith("IWAD") || wadHead.startsWith("PWAD") ||
            wadHead.startsWith("WAD2") || wadHead.startsWith("WAD3"))
            return {ModuleFormat::WAD, 0, QStringLiteral("WAD archive"), {}};
    }

    // SCE PUP magic is authoritative and must precede loose firmware probes.
    if (file.size() >= 8) {
        const QByteArray pupHead = file.read(qMin<qint64>(file.size(), 0x80));
        file.seek(0);
        if (hasPs3PupMagic(pupHead))
            return {ModuleFormat::PS3_PUP, 0,
                    QStringLiteral("Sony Computer Entertainment Update Package (PUP)"), {}};
    }

    // PlayStation 2 ROMDIR can begin at offset zero (IOPRP images) or later
    // inside a 4 MiB BIOS dump. The required RESET/ROMDIR/EXTINFO triplet and
    // section sizes make this substantially stronger than an extension guess.
    if (file.size() >= 64) {
        const qint64 probeSize = qMin<qint64>(file.size(), 16LL * 1024LL * 1024LL);
        const QByteArray romProbe = file.read(probeSize);
        file.seek(0);
        const qint64 romdirOffset = findPs2Romdir(romProbe);
        if (romdirOffset >= 0)
            return {ModuleFormat::PS2_ROMDIR, quint32(romdirOffset),
                    QStringLiteral("PlayStation 2 ROMDIR / IOPRP image"), {}};
    }

    // Encrypted AppX/MSIX family (EXPH/EXBH/EXSH). The clear footer and
    // AppxBlockMap preserve the file tree while individual payloads remain encrypted.
    if (file.size() >= 6) {
        const QByteArray eaxHead = file.read(6);
        file.seek(0);
        if (eaxHead.startsWith("EXPH") || eaxHead.startsWith("EXSH") || eaxHead.startsWith("EXBH")) {
            const QString suffix = QFileInfo(filePath).suffix().toLower();
            if (eaxHead.startsWith("EXBH"))
                return {suffix.contains(QStringLiteral("msix")) ? ModuleFormat::EMSIXBUNDLE : ModuleFormat::EAPPXBUNDLE, 0,
                        QStringLiteral("Encrypted AppX/MSIX bundle"), {}};
            return {suffix.contains(QStringLiteral("msix")) ? ModuleFormat::EMSIX : ModuleFormat::EAPPX, 0,
                    QStringLiteral("Encrypted AppX/MSIX package"), {}};
        }
    }

    // Siemens containers must be recognised from positioned reads. Falling
    // through to the generic detector would read an entire multi-gigabyte file.
    if (file.size() >= 31) {
        const QByteArray head = file.read(64);
        file.seek(0);
        if (head.size() >= 31 && std::memcmp(head.constData(), "FSF\0", 4) == 0 &&
            readBe16(head, 20) == 1 && readBe16(head, 22) >= 15 &&
            readBe16(head, 24) == 1 && quint8(head.at(30)) > 0)
            return {ModuleFormat::SIEMENS_FSF, 0,
                    QStringLiteral("Siemens FSF Windows CE flash-file archive"), {}};
        if (isSiemensFwfHeader(head))
            return {ModuleFormat::SIEMENS_FWF, 0,
                    QStringLiteral("Siemens FWF OMS firmware archive"), {}};
    }
    if (file.size() >= 4) {
        char tailMagic[4];
        if (file.seek(file.size() - 4) && file.read(tailMagic, 4) == 4) {
            const QByteArray tail(tailMagic, 4);
            if (readLe32(tail, 0) == 0x03031998U) {
                file.seek(0);
                return {ModuleFormat::SIEMENS_IMG, 0,
                        QStringLiteral("Siemens ProSave IMG firmware container"), {}};
            }
        }
        file.seek(0);
    }

    // Siemens Basic Panel ADONIS images are raw linked ARM memory images rather
    // than ELF/PE files. Confirm the characteristic 0x20100000 vector veneer
    // and then require an ADONIS/SMART marker in the bounded tail probe.
    if (file.size() >= 0x100) {
        const QByteArray head = file.read(qMin<qint64>(file.size(), 0x400));
        file.seek(0);
        if (isSiemensAdonisFlatHeader(head)) {
            const qint64 tailSize = qMin<qint64>(file.size(), 2LL * 1024LL * 1024LL);
            if (file.seek(file.size() - tailSize)) {
                const QByteArray tail = file.read(tailSize);
                if (tail.contains("ADONIS") || tail.contains("SMART_OS")) {
                    file.seek(0);
                    return {ModuleFormat::SIEMENS_ADONIS, 0,
                            QStringLiteral("Siemens ADONIS / SMART_OS flat ARM image"), {}};
                }
            }
            file.seek(0);
        }
    }

    // Windows Phone Store XAP envelope: clear PlayReady header followed by an
    // encrypted application payload. It is not a ZIP until decrypted.
    if (file.size() >= 0x20) {
        const QByteArray xapHead = file.read(0x20);
        file.seek(0);
        if (isPlayReadyXapHeader(xapHead))
            return {ModuleFormat::XAP, 0,
                    QStringLiteral("Windows Phone XAP (PlayReady encrypted)"), {}};
    }

    if (file.size() >= 4) {
        file.seek(0);
        const QByteArray magic = file.read(4);
        file.seek(0);
        if (magic == QByteArray("QED\0", 4))
            return {ModuleFormat::QED, 0, QStringLiteral("QEMU Enhanced Disk (QED)"), {}};
        if (magic == "OOOM" || magic == "MOOO") {
            file.seek(4);
            const auto header = file.read(4);
            if (header.size() == 4 && (header == QByteArray("\0\0\0\2", 4) ||
                header == QByteArray("\0\0\0\3", 4) || header == QByteArray("\0\0\0\1", 4) ||
                header == QByteArray("\1\0\0\0", 4)))
                return {ModuleFormat::COW, 0, QStringLiteral("Legacy QEMU / UML COW disk"), {}};
            file.seek(0);
        }
    }
    if (file.size() >= 256) {
        const QByteArray head = file.read(256);
        file.seek(0);
        if ((readLe32(head, 0) == 0x02468ACEU &&
             (readLe32(head, 4) == 1 || readLe32(head, 4) == 2)) ||
            (head.startsWith("Bochs Virtual HD Image") && head[22] == 0 &&
             head.mid(32, 8) == QByteArray("Redolog\0", 8)))
            return {ModuleFormat::BOCHS, 0, QStringLiteral("Bochs disk image"), {}};
    }

    // QCOW/QCOW2: big-endian QFI\xFB magic followed by version 1, 2 or 3.
    if (file.size() >= 8) {
        char magic[8];
        if (file.seek(0) && file.read(magic, 8) == 8 &&
            static_cast<unsigned char>(magic[0]) == 0x51 &&
            static_cast<unsigned char>(magic[1]) == 0x46 &&
            static_cast<unsigned char>(magic[2]) == 0x49 &&
            static_cast<unsigned char>(magic[3]) == 0xFB) {
            const quint32 version =
                (quint32(static_cast<unsigned char>(magic[4])) << 24) |
                (quint32(static_cast<unsigned char>(magic[5])) << 16) |
                (quint32(static_cast<unsigned char>(magic[6])) << 8) |
                quint32(static_cast<unsigned char>(magic[7]));
            if (version >= 1 && version <= 3) {
                file.seek(0);
                return {version == 1 ? ModuleFormat::QCOW : ModuleFormat::QCOW2, 0,
                        version == 1 ? QStringLiteral("QEMU Copy-On-Write image (QCOW)")
                                     : QStringLiteral("QEMU Copy-On-Write image (QCOW2)"), {}};
            }
        }
        file.seek(0);
    }

    // Windows CE wrapper/XIP headers live near the beginning. IMGFS can be
    // placed later in an NB0 image, so known CE firmware extensions receive a
    // bounded whole-image UUID scan without penalising unrelated disk images.
    const QByteArray winceHead = file.read(qMin<qint64>(file.size(), 1024LL * 1024LL));
    file.seek(0);
    const QString winceSuffix = QFileInfo(filePath).suffix().toLower();
    const bool scanImgfs = winceSuffix == QStringLiteral("bin") ||
                           winceSuffix == QStringLiteral("nb0") ||
                           winceSuffix == QStringLiteral("nbf") ||
                           winceSuffix == QStringLiteral("fim") ||
                           winceSuffix == QStringLiteral("rom") ||
                           winceSuffix == QStringLiteral("imgfs");
    if (isCueSheetDocument(winceHead)) {
        file.seek(0);
        return {ModuleFormat::CUE_BIN, 0, QStringLiteral("CDRWIN BIN/CUE optical image"), {}};
    }
    if (file.size() >= 512 + 28) {
        const qint64 scanLimit = qMin<qint64>(file.size() - 28, 64 * 1024 * 1024);
        for (qint64 offset = 0; offset <= scanLimit; offset += 512) {
            if (!file.seek(offset)) break;
            const QByteArray prefix = file.read(28);
            if (prefix.size() != 28 || !isNsisSignature(prefix.mid(4, 16))) continue;
            const quint32 flags = readLe32(prefix, 0);
            const quint32 headerSize = readLe32(prefix, 20);
            const quint32 archiveSize = readLe32(prefix, 24);
            if ((flags & ~0x0fU) == 0 && headerSize >= 68 &&
                archiveSize >= 28 && quint64(archiveSize) <= quint64(file.size() - offset))
                return {ModuleFormat::NSIS, quint32(offset),
                        QStringLiteral("Nullsoft Scriptable Install System installer"), {}};
        }
        file.seek(0);
    }
    if (isWindowsCeRomHeader(winceHead) ||
        (scanImgfs && file.size() > winceHead.size() && fileContainsImgfs(file))) {
        file.seek(0);
        return {ModuleFormat::WINCE_ROM, 0, QStringLiteral("Windows CE ROM / IMGFS"), {}};
    }
    if (DotNetResourcesModule::hasCandidateHeader(winceHead)) {
        file.seek(0);
        return {ModuleFormat::DOTNET_RESOURCES, 0, QStringLiteral(".NET binary resources"), {}};
    }
    if (isResxDocument(winceHead)) {
        file.seek(0);
        return {ModuleFormat::RESX, 0, QStringLiteral(".NET XML resource (RESX)"), {}};
    }
    file.seek(0);

    // IMG/IMA/VFD are headerless raw sector streams. The extension identifies
    // the family and an exact standard capacity supplies the geometry. Strong
    // firmware/optical signatures above retain priority because .img is shared.
    if (hasRawPcFloppyExtension(filePath) &&
        !looksPartitionedRawDisk(winceHead, file.size())) {
        const fs::FloppyGeometry geometry = fs::floppyGeometryForCapacity(file.size());
        if (geometry.valid())
            return {ModuleFormat::FLOPPY_IMAGE, 0, floppyDescription(geometry), {}};
    }

    // VHD fixed disks identify themselves only with the trailing footer. Dynamic
    // and differencing disks usually also mirror the same footer at the front.
    if (file.size() >= 512) {
        char footer[8];
        file.seek(0);
        if (file.seek(file.size() - 512) && file.read(footer, 8) == 8 &&
            std::memcmp(footer, "conectix", 8) == 0) {
            file.seek(0);
            return {ModuleFormat::VHD, 0, QStringLiteral("Microsoft Virtual Hard Disk (VHD)"), {}};
        }
        file.seek(0);
        if (file.read(footer, 8) == 8 && std::memcmp(footer, "conectix", 8) == 0) {
            file.seek(0);
            return {ModuleFormat::VHD, 0, QStringLiteral("Microsoft Virtual Hard Disk (VHD)"), {}};
        }
        file.seek(0);
    }

    // VHDX: the 64 KiB file header starts with little-endian "vhdxfile".
    if (file.size() >= 8) {
        char magic[8];
        if (file.seek(0) && file.read(magic, 8) == 8 &&
            std::memcmp(magic, "vhdxfile", 8) == 0) {
            file.seek(0);
            return {ModuleFormat::VHDX, 0, QStringLiteral("Microsoft Virtual Hard Disk v2 (VHDX)"), {}};
        }
        file.seek(0);
    }

    if (file.size() >= 4) {
        const QByteArray head = file.read(512);
        if (AsarModule::isHeader(head)) {
            file.seek(0);
            return {ModuleFormat::ASAR, 0, QStringLiteral("Electron ASAR archive"), {}};
        }
        if (isTarHeader(head)) {
            file.seek(0);
            return {ModuleFormat::TAR, 0, QStringLiteral("TAR archive"), {}};
        }
        file.seek(0);
    }

    // Microsoft System Deployment Image.
    if (file.size() >= 8) {
        char magic[8];
        if (file.seek(0) && file.read(magic, 8) == 8 &&
            std::memcmp(magic, "$SDI0001", 8) == 0) {
            file.seek(0);
            return {ModuleFormat::SDI, 0, QStringLiteral("System Deployment Image (SDI)"), {}};
        }
        file.seek(0);
    }

    // XVA: a TAR archive whose first member is the appliance descriptor ova.xml.
    if (file.size() >= 512) {
        char tarHead[512] = {0};
        if (file.seek(0) && file.read(tarHead, 512) == 512 &&
            std::memcmp(tarHead, "ova.xml", 7) == 0) {
            file.seek(0);
            return {ModuleFormat::XVA, 0, QStringLiteral("Xen Virtual Appliance (XVA)"), {}};
        }
        file.seek(0);
    }

    // Linux swap stores its magic in the last 10 bytes of the first 4 KiB page.
    if (file.size() >= 4096) {
        char magic[10];
        if (file.seek(4096 - 10) && file.read(magic, 10) == 10 &&
            (std::memcmp(magic, "SWAP-SPACE", 10) == 0 ||
             std::memcmp(magic, "SWAPSPACE2", 10) == 0)) {
            file.seek(0);
            return {ModuleFormat::SWAP, 0, QStringLiteral("Linux swap"), {}};
        }
        file.seek(0);
    }

    // LVM2 physical volume label is normally in one of the first four sectors.
    if (file.size() >= 4 * 512) {
        for (int i = 0; i < 4; ++i) {
            char sector[512];
            if (!file.seek(qint64(i) * 512) || file.read(sector, 512) != 512)
                break;
            if (std::memcmp(sector, "LABELONE", 8) == 0 &&
                std::memcmp(sector + 0x18, "LVM2 001", 8) == 0) {
                file.seek(0);
                return {ModuleFormat::LVM, 0, QStringLiteral("Linux LVM2 physical volume"), {}};
            }
        }
        file.seek(0);
    }

    // Linux MD RAID member superblocks. DiscUtils checks v1.1 at the start,
    // v1.2 at 4 KiB, v1.0 near the end, and v0.90 near the end.
    if (file.size() >= 512) {
        const qint64 offsets[] = {
            0,
            4096,
            alignDown(file.size() - 8192, 65536),
            alignDown(file.size() - 65536, 512)
        };
        const quint32 minors[] = {1, 2, 0, 9};
        for (int i = 0; i < 4; ++i) {
            if (offsets[i] < 0 || offsets[i] + 512 > file.size())
                continue;
            if (file.seek(offsets[i])) {
                const QByteArray sb = file.read(512);
                if (looksLinuxRaidSuperblock(sb, 0, minors[i])) {
                    file.seek(0);
                    return {ModuleFormat::LINUX_RAID, 0, QStringLiteral("Linux MD RAID member"), {}};
                }
            }
        }
        file.seek(0);
    }

    if (file.size() >= 0xc00 + 512) {
        char priv[8];
        if (file.seek(0xc00) && file.read(priv, 8) == 8 &&
            std::memcmp(priv, "PRIVHEAD", 8) == 0) {
            file.seek(0);
            return {ModuleFormat::DYNAMIC_DISK, 0, QStringLiteral("Windows Dynamic Disk (LDM)"), {}};
        }
        file.seek(0);
    }

    // Virtual disk signatures take precedence over filesystem signatures in
    // their allocated payload blocks.
    if (file.size() >= 72) {
        char pre[72];
        if (file.seek(0) && file.read(pre, 72) == 72 &&
            readLe32(QByteArray(pre, 72), 64) == 0xBEDA107FU) {
            file.seek(0);
            return {ModuleFormat::VDI, 0,
                    QStringLiteral("VirtualBox Disk Image (VDI)"), {}};
        }
        file.seek(0);
    }

    // Standalone JFS volumes can carry a 55AA boot signature and arbitrary
    // bytes in the MBR table area. Recognise the authoritative aggregate
    // superblock before treating those bytes as a partition table.
    QByteArray firstSector;
    if (file.size() >= 512 && file.seek(0))
        firstSector = file.read(512);
    const bool authoritativeOs2Layout = hasAuthoritativeOs2Layout(firstSector, file.size());
    const qint64 earlyJfsOffsets[] = {0x8000, 0xF000};
    for (qint64 superOffset : earlyJfsOffsets) {
        if (file.size() < superOffset + 24) continue;
        char raw[24];
        if (!file.seek(superOffset) || file.read(raw, sizeof(raw)) != qint64(sizeof(raw)))
            continue;
        const QByteArray sb(raw, int(sizeof(raw)));
        const quint32 version = readLe32(sb, 4);
        const quint32 blockSize = readLe32(sb, 16);
        const quint16 blockShift = readLe16(sb, 20);
        if (std::memcmp(raw, "JFS1", 4) == 0 &&
            (version == 1 || version == 2) && blockSize >= 512 && blockSize <= 4096 &&
            (blockSize & (blockSize - 1)) == 0 && blockShift >= 9 && blockShift <= 12 &&
            (quint32(1) << blockShift) == blockSize) {
            if (!authoritativeOs2Layout) {
                file.seek(0);
                return {ModuleFormat::JFS, 0, QStringLiteral("IBM Journaled File System (JFS) volume"), {}};
            }
            break;
        }
    }
    file.seek(0);
    if (hasRecoverableJfsPartition(file, firstSector))
        return {ModuleFormat::RAW_DISK, 0, QStringLiteral("Raw disk image with JFS partition"), {}};
    if (fs::hasAmigaRdb(ufsStore))
        return {ModuleFormat::RAW_DISK, 0, QStringLiteral("Amiga RDB disk image"), {}};

    // Stubless OS/2 executables begin directly with NE/LE/LX. Also recognise
    // complete FEALIST sidecars before the permissive MBR probe.
    if (file.size() >= 4) {
        const QByteArray prefix = file.read(qMin<qint64>(file.size(), 256LL * 1024LL));
        file.seek(0);
        const ModuleFormatInfo direct = directOs2Executable(prefix);
        if (direct.format != ModuleFormat::Unknown) return direct;
        if (file.size() <= 64LL * 1024LL * 1024LL &&
            prefix.size() >= 4 && readLe32(prefix, 0) == quint32(file.size())) {
            const QByteArray candidate = file.readAll();
            file.seek(0);
            if (isOs2EaList(candidate))
                return {ModuleFormat::OS2_EA, 0, QStringLiteral("OS/2 extended attribute list (FEALIST)"), {}};
        }
    }

    if (file.size() >= 512) {
        char mbr[512];
        if (file.seek(0) && file.read(mbr, 512) == 512 &&
            (looksPartitionedRawDisk(QByteArray(mbr, 512), file.size()) ||
             fs::hasMbrOrGptPartitionTable(ufsStore) ||
             hasAuthoritativeOs2Layout(QByteArray(mbr, 512), file.size()))) {
            file.seek(0);
            return {ModuleFormat::RAW_DISK, 0, QStringLiteral("Raw disk image"), {}};
        }
        file.seek(0);
    }

    if (file.size() >= 1024) {
        char head[1024];
        if (file.seek(0) && file.read(head, 1024) == 1024 &&
            looksApplePartitionMap(QByteArray(head, 1024))) {
            file.seek(0);
            return {ModuleFormat::RAW_DISK, 0, QStringLiteral("Raw Apple Partition Map disk image"), {}};
        }
        file.seek(0);
    }

    // VDI: 64-byte text pre-header followed by little-endian signature 0xBEDA107F.
    if (file.size() >= 72) {
        char pre[72];
        if (file.seek(0) && file.read(pre, 72) == 72) {
            const QByteArray data(pre, 72);
            if (readLe32(data, 64) == 0xBEDA107FU) {
                file.seek(0);
                return {ModuleFormat::VDI, 0, QStringLiteral("VirtualBox Disk Image (VDI)"), {}};
            }
        }
        file.seek(0);
    }

    // ext2/3/4 superblock magic 0xEF53 at offset 0x438 (1024 + 56), probed cheaply
    // so a multi-GB ext image is not fully read just to sniff it.
    if (file.size() >= 0x438 + 2) {
        char m[2];
        if (file.seek(0x438) && file.read(m, 2) == 2 &&
            static_cast<unsigned char>(m[0]) == 0x53 && static_cast<unsigned char>(m[1]) == 0xEF) {
            file.seek(0);
            return {ModuleFormat::EXT, 0, QStringLiteral("ext2/ext3/ext4 volume"), {}};
        }
        file.seek(0);
    }

    if (file.size() >= 0x10040 + 8) {
        char magic[8];
        if (file.seek(0x10040) && file.read(magic, 8) == 8 &&
            std::memcmp(magic, "_BHRfS_M", 8) == 0) {
            file.seek(0);
            return {ModuleFormat::BTRFS, 0, QStringLiteral("Btrfs volume"), {}};
        }
        file.seek(0);
    }

    // IBM JFS aggregate superblocks live at fixed offsets 0x8000 and 0xF000.
    // Probe both so a volume with a damaged primary copy remains discoverable.
    const qint64 jfsSuperOffsets[] = {0x8000, 0xF000};
    for (qint64 superOffset : jfsSuperOffsets) {
        if (file.size() >= superOffset + 80) {
            char raw2[80];
            if (file.seek(superOffset) && file.read(raw2, sizeof(raw2)) == qint64(sizeof(raw2)) &&
                std::memcmp(raw2, "J2FS", 4) == 0) {
                const auto* sb = reinterpret_cast<const unsigned char*>(raw2);
                const quint32 version = (quint32(sb[4]) << 24) | (quint32(sb[5]) << 16) |
                                        (quint32(sb[6]) << 8) | sb[7];
                const quint32 blockSize = (quint32(sb[64]) << 24) | (quint32(sb[65]) << 16) |
                                          (quint32(sb[66]) << 8) | sb[67];
                if (version == 2 && blockSize >= 512 && blockSize <= 4096 &&
                    (blockSize & (blockSize - 1)) == 0) {
                    file.seek(0);
                    return {ModuleFormat::JFS2, 0, QStringLiteral("AIX JFS2 volume"), {}};
                }
            }
        }
        if (file.size() < superOffset + 24) continue;
        char raw[24];
        if (!file.seek(superOffset) || file.read(raw, sizeof(raw)) != qint64(sizeof(raw)))
            continue;
        const QByteArray sb(raw, int(sizeof(raw)));
        const quint32 version = readLe32(sb, 4);
        const quint32 blockSize = readLe32(sb, 16);
        const quint16 blockShift = readLe16(sb, 20);
        if (std::memcmp(raw, "JFS1", 4) == 0 &&
            (version == 1 || version == 2) &&
            blockSize >= 512 && blockSize <= 4096 &&
            (blockSize & (blockSize - 1)) == 0 &&
            blockShift >= 9 && blockShift <= 12 &&
            (quint32(1) << blockShift) == blockSize) {
            file.seek(0);
            return {ModuleFormat::JFS, 0, QStringLiteral("IBM Journaled File System (JFS) volume"), {}};
        }
    }
    file.seek(0);

    // Identify HPFS by its superblock magics; valid boot sectors may omit the label.
    if (file.size() >= 17 * 512) {
        char superRaw[24];
        if (file.seek(16 * 512) &&
            file.read(superRaw, sizeof(superRaw)) == qint64(sizeof(superRaw))) {
            const QByteArray sb(superRaw, int(sizeof(superRaw)));
            if (readLe32(sb, 0) == 0xF995E849U &&
                readLe32(sb, 4) == 0xFA53E9C5U &&
                readLe32(sb, 12) >= 18 && readLe32(sb, 16) >= 20) {
                file.seek(0);
                return {ModuleFormat::HPFS, 0, QStringLiteral("IBM/Microsoft HPFS volume"), {}};
            }
        }
        file.seek(0);
    }

    if (file.size() >= 4) {
        char magic[4];
        if (file.seek(0) && file.read(magic, 4) == 4 &&
            std::memcmp(magic, "XFSB", 4) == 0) {
            file.seek(0);
            return {ModuleFormat::XFS, 0, QStringLiteral("XFS volume"), {}};
        }
        file.seek(0);
    }

    if (file.size() >= 4) {
        char magic[4];
        if (file.seek(0) && file.read(magic, 4) == 4 &&
            std::memcmp(magic, "hsqs", 4) == 0) {
            file.seek(0);
            return {ModuleFormat::SQUASHFS, 0, QStringLiteral("SquashFS image"), {}};
        }
        file.seek(0);
    }

    if (file.size() >= 1026) {
        char sig[2];
        if (file.seek(1024) && file.read(sig, 2) == 2) {
            const quint16 hfsSig =
                (quint16(static_cast<unsigned char>(sig[0])) << 8) |
                quint16(static_cast<unsigned char>(sig[1]));
            if (hfsSig == 0x482b) {
                file.seek(0);
                return {ModuleFormat::HFSPLUS, 0, QStringLiteral("HFS+ volume"), {}};
            }
            if (hfsSig == 0x4858) {
                file.seek(0);
                return {ModuleFormat::HFSPLUS, 0, QStringLiteral("HFSX volume"), {}};
            }
        }
        file.seek(0);
    }

    if (file.size() >= 17 * kOpticalMode2SectorSize &&
        file.size() % kOpticalMode2SectorSize == 0) {
        const qint64 bytes = qMin<qint64>(file.size(), 80 * kOpticalMode2SectorSize);
        if (file.seek(0)) {
            const QByteArray mode2Head = file.read(bytes);
            if (isMode2UdfDescriptor(mode2Head)) {
                file.seek(0);
                return {ModuleFormat::UDF, 0, QStringLiteral("UDF (raw Mode 2 optical image)"), {}};
            }
            if (isMode2IsoDescriptor(mode2Head)) {
                file.seek(0);
                return {ModuleFormat::ISO9660, 0, QStringLiteral("ISO 9660 (raw Mode 2 optical image)"), {}};
            }
        }
        file.seek(0);
    }

    // Scan for NSR02/NSR03 before ISO detection so UDF bridge discs open as UDF.
    {
        const qint64 vrsStart = 0x8000;
        for (int i = 0; i < 64; ++i) {
            const qint64 s = vrsStart + qint64(i) * 2048;
            if (s + 6 > file.size()) break;
            char vsd[6];
            if (!file.seek(s) || file.read(vsd, 6) != 6) break;
            const char* id = vsd + 1;
            if (std::memcmp(id, "NSR02", 5) == 0 || std::memcmp(id, "NSR03", 5) == 0) {
                file.seek(0);
                return {ModuleFormat::UDF, 0, QStringLiteral("UDF (Universal Disk Format) image"), {}};
            }
            if (std::memcmp(id, "BEA01", 5) != 0 && std::memcmp(id, "BOOT2", 5) != 0 &&
                std::memcmp(id, "CD001", 5) != 0 && std::memcmp(id, "CDW02", 5) != 0 &&
                std::memcmp(id, "TEA01", 5) != 0)
                break;  // unknown descriptor -> end of VRS
        }
        file.seek(0);
    }

    // Probe the ISO descriptor at sector 16 with a five-byte read.
    // This avoids loading the full image or matching the firmware heuristic.
    if (file.size() >= 0x8001 + 5) {
        char magic[5];
        if (file.seek(0x8001) && file.read(magic, 5) == 5 &&
            std::memcmp(magic, "CD001", 5) == 0) {
            return {ModuleFormat::ISO9660, 0, QStringLiteral("ISO 9660 image"), {}};
        }
        file.seek(0);
    }

    if (QFileInfo(filePath).suffix().compare(QStringLiteral("zpaq"), Qt::CaseInsensitive) == 0 ||
        (pakStore->validate() && ZpaqModule::hasHeader(pakStore)))
        return {ModuleFormat::ZPAQ, 0, QStringLiteral("ZPAQ archive"), {}};

    const QByteArray data = file.readAll();
    if (data.size() < 2) {
        return {ModuleFormat::Unknown, 0, {}, QStringLiteral("File troppo piccolo")};
    }

    if (ZpaqModule::hasHeader(data, file.size()))
        return {ModuleFormat::ZPAQ, 0, QStringLiteral("ZPAQ archive"), {}};


    if (data.size() >= 64 && readLe32(data, data.size() - 4) == 0x03031998U) {
        return {ModuleFormat::SIEMENS_IMG, 0, QStringLiteral("Siemens ProSave IMG firmware container"), {}};
    }

    if (data.size() >= 31 && std::memcmp(data.constData(), "FSF\0", 4) == 0 &&
        readBe16(data, 20) == 1 && readBe16(data, 22) >= 15 &&
        readBe16(data, 24) == 1 && quint8(data.at(30)) > 0) {
        return {ModuleFormat::SIEMENS_FSF, 0,
                QStringLiteral("Siemens FSF Windows CE flash-file archive"), {}};
    }

    if (DotNetResourcesModule::hasCandidateHeader(data))
        return {ModuleFormat::DOTNET_RESOURCES, 0, QStringLiteral(".NET binary resources"), {}};
    if (isResxDocument(data)) {
        return {ModuleFormat::RESX, 0, QStringLiteral(".NET XML resource (RESX)"), {}};
    }

    const bool fwfHeader = data.size() >= 2 &&
        static_cast<unsigned char>(data[0]) == 0x03 &&
        static_cast<unsigned char>(data[1]) == 0xA1;
    const bool fwfName = QFileInfo(filePath).suffix().compare(
        QStringLiteral("fwf"), Qt::CaseInsensitive) == 0;
    if (fwfHeader || (fwfName && (data.contains("InPlaceBlob") ||
        data.contains("FirmwareFile") || data.contains("FWF_")))) {
        return {ModuleFormat::SIEMENS_FWF, 0, QStringLiteral("Siemens FWF OMS firmware archive"), {}};
    }

    if (data.size() >= 8 && data.left(8) == QByteArray("SZDD\x88\xF0\x27\x33", 8)) {
        return {ModuleFormat::SZDD, 0, QStringLiteral("Microsoft Compress SZDD archive"), {}};
    }
    if (data.size() >= 8 && data.left(8) == QByteArray("KWAJ\x88\xF0\x27\xD1", 8))
        return {ModuleFormat::KWAJ, 0, QStringLiteral("Microsoft KWAJ compressed file"), {}};
    if (data.size() >= 8 && data.left(8) == QByteArray("AFCWGPSM", 8))
        return {ModuleFormat::XBCOMPRESS, 0, QStringLiteral("Microsoft XBCOMPRESS file"), {}};

    if (data.size() >= 4 && std::memcmp(data.constData(), "MSCF", 4) == 0) {
        return {ModuleFormat::CAB, 0, QStringLiteral("Microsoft Cabinet (CAB) archive"), {}};
    }

    if (data.size() >= 8 && std::memcmp(data.constData(), "MSWIM\0\0\0", 8) == 0) {
        return {ModuleFormat::WIM, 0, QStringLiteral("Windows Imaging (WIM) image"), {}};
    }

    if (hasTibLegacyHeader(data)) return {ModuleFormat::TIB, 0, QStringLiteral("Acronis TIB backup"), {}};
    if (hasTibxHeader(data)) return {ModuleFormat::TIBX, 0, QStringLiteral("Acronis TIBX backup"), {}};

    // VMDK hosted sparse extent: "KDMV" magic at offset 0.
    if (data.size() >= 4 && std::memcmp(data.constData(), "KDMV", 4) == 0) {
        return {ModuleFormat::VMDK, 0, QStringLiteral("VMware Virtual Disk (VMDK)"), {}};
    }

    if (data.size() >= 4) {
        const QByteArray magic = data.left(4);
        const unsigned char* signature = reinterpret_cast<const unsigned char*>(magic.constData());
        if (signature[0] == 0xA5 && signature[1] == 0x96 &&
            ((signature[2] == 0x0A && signature[3] == 0x00) ||
             (signature[2] == 0x0A && signature[3] == 0x0A) ||
             (signature[2] == 0x00 && signature[3] == 0x14) ||
             (signature[2] == 0x14 && signature[3] == 0x0A) ||
             (signature[2] == 0xFF && signature[3] == 0xFF) ||
             (signature[2] == 0xFE && signature[3] == 0xFF) ||
             (signature[2] == 0xFD && signature[3] == 0xFF))) {
            return {ModuleFormat::OS2_PACK, 0, QStringLiteral("IBM/Microsoft OS/2 PACK/PACK2 archive"), {}};
        }
        if (magic == QByteArrayLiteral("XBEH")) {
            return {ModuleFormat::XBE, 0, QStringLiteral("Original Xbox Executable (XBE)"), {}};
        }
        if (magic == QByteArrayLiteral("XEX1")) {
            return {ModuleFormat::XEX, 0, QStringLiteral("Xbox 360 Executable (XEX1)"), {}};
        }
        if (magic == QByteArrayLiteral("XEX2")) {
            return {ModuleFormat::XEX, 0, QStringLiteral("Xbox 360 Executable (XEX2)"), {}};
        }
        if (magic == QByteArrayLiteral("XUIZ")) {
            return {ModuleFormat::XUIZ, 0, QStringLiteral("Xbox 360 XUIZ archive"), {}};
        }
        if (magic == QByteArrayLiteral("LIVE") || magic == QByteArrayLiteral("PIRS")) {
            return {ModuleFormat::LIVE_PIRS, 0, QStringLiteral("Xbox 360 STFS LIVE/PIRS container"), {}};
        }
        if (magic == QByteArrayLiteral("CON ")) {
            return {ModuleFormat::CON, 0, QStringLiteral("Xbox 360 STFS CON container"), {}};
        }
    }

    // NTFS boot sector: "NTFS    " OEM name at offset 3 plus the 0x55AA signature.
    if (data.size() >= 512 &&
        static_cast<unsigned char>(data[510]) == 0x55 &&
        static_cast<unsigned char>(data[511]) == 0xAA &&
        std::memcmp(data.constData() + 3, "NTFS    ", 8) == 0) {
        return {ModuleFormat::NTFS, 0, QStringLiteral("Microsoft NTFS volume"), {}};
    }

    if (data.size() >= 512 &&
        std::memcmp(data.constData(), "regf", 4) == 0) {
        return {ModuleFormat::REGISTRY, 0, QStringLiteral("Windows Registry hive"), {}};
    }

    // exFAT boot sector: "EXFAT   " OEM name at offset 3 plus the 0x55AA signature.
    if (data.size() >= 512 &&
        static_cast<unsigned char>(data[510]) == 0x55 &&
        static_cast<unsigned char>(data[511]) == 0xAA &&
        std::memcmp(data.constData() + 3, "EXFAT   ", 8) == 0) {
        return {ModuleFormat::EXFAT, 0, QStringLiteral("Microsoft exFAT volume"), {}};
    }

    // The filesystem label is informational; validate the BPB when it is absent.
    if (data.size() >= 512 &&
        static_cast<unsigned char>(data[510]) == 0x55 &&
        static_cast<unsigned char>(data[511]) == 0xAA &&
        ((data.size() >= 57 && std::memcmp(data.constData() + 54, "FAT", 3) == 0) ||
         (data.size() >= 85 && std::memcmp(data.constData() + 82, "FAT", 3) == 0) ||
         hasFatBpb(data))) {
        return {ModuleFormat::FAT, 0, QStringLiteral("FAT volume"), {}};
    }

    if (isOs2EaList(data))
        return {ModuleFormat::OS2_EA, 0, QStringLiteral("OS/2 extended attribute list (FEALIST)"), {}};

    const ModuleFormatInfo direct = directOs2Executable(data);
    if (direct.format != ModuleFormat::Unknown) return direct;

    if (readLe16(data, 0) != 0x5A4D) {
        if (QFileInfo(filePath).suffix().compare(QStringLiteral("br"), Qt::CaseInsensitive) == 0)
            return {ModuleFormat::BROTLI, 0, QStringLiteral("Brotli compressed stream"), {}};
        return {ModuleFormat::Unknown, 0, {}, QStringLiteral("Firma MZ, NE, LE, LX, XBEH, XEX1 o XEX2 assente")};
    }

    ModuleFormatInfo info;
    info.format = ModuleFormat::DosMZ;
    info.description = QStringLiteral("DOS MZ executable");

    if (data.size() < 0x40) {
        return info;
    }

    const quint32 newHeaderOffset = readLe32(data, 0x3C);
    info.headerOffset = newHeaderOffset;

    if (newHeaderOffset >= quint32(data.size()) || newHeaderOffset + 2 > quint32(data.size())) {
        return info;
    }

    const quint16 signature16 = readLe16(data, newHeaderOffset);
    if (signature16 == 0x454E) {
        info.format = ModuleFormat::NE;
        info.description = QStringLiteral("New Executable (NE)");
        return info;
    }
    if (signature16 == 0x454C) {
        info.format = ModuleFormat::LE;
        info.description = QStringLiteral("Linear Executable (LE)");
        return info;
    }
    if (signature16 == 0x584C) {
        info.format = ModuleFormat::LX;
        info.description = QStringLiteral("Linear Executable (LX)");
        return info;
    }

    if (newHeaderOffset + 4 <= quint32(data.size()) && readLe32(data, newHeaderOffset) == 0x00004550) {
        info.format = ModuleFormat::PE;
        info.description = QStringLiteral("Portable Executable (PE)");
        return info;
    }

    return info;
}

ModuleFormatInfo ModuleFormatDetector::detectBuffer(const QByteArray &data)
{
    if (data.size() >= 512 &&
        std::memcmp(data.constData() + data.size() - 512, "koly", 4) == 0)
        return {ModuleFormat::DMG, 0, QStringLiteral("Apple UDIF disk image (DMG)"), {}};
    if (data.size() >= 56) {
        const fs::ByteStorePtr sfsStore = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()),
            static_cast<std::size_t>(data.size()));
        if (fs::AmigaSfsReader::detectBlockSize(sfsStore))
            return {ModuleFormat::AMIGA_VOLUME, 0, QStringLiteral("Amiga SmartFilesystem volume"), {}};
    }
    if (data.size() >= 4 && data.startsWith("PFS") &&
        (static_cast<unsigned char>(data[3]) == 1 || static_cast<unsigned char>(data[3]) == 2))
        return {ModuleFormat::AMIGA_VOLUME, 0, QStringLiteral("Amiga PFS3 volume"), {}};
    if (DmsModule::hasPrefix(data))
        return {ModuleFormat::AMIGA_DMS, 0, QStringLiteral("Amiga DiskMasher archive"), {}};
    if (data.size() >= 12) {
        fs::MemoryStore store(reinterpret_cast<const std::uint8_t*>(data.constData()),
                              static_cast<std::size_t>(data.size()));
        if (fs::hasNrgFooter(store))
            return {ModuleFormat::NRG, 0, QStringLiteral("Nero optical disc image"), {}};
    }
    if (fs::hasNhdPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())))
        return {ModuleFormat::NHD, 0, QStringLiteral("T98-Next NHD disk image"), {}};
    if (fs::hasHdxPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())))
        return {ModuleFormat::HDX, 0, QStringLiteral("86Box HDX disk image"), {}};
    if (data.startsWith("sprs"))
        return {ModuleFormat::SPARSEIMAGE, 0, QStringLiteral("Apple sparseimage disk image"), {}};
    if (fs::hasCloopPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                           std::size_t(data.size())))
        return {ModuleFormat::CLOOP, 0, QStringLiteral("Compressed loop disk image"), {}};
    if (Qnx6Module::hasPrefix(data))
        return {ModuleFormat::QNX6, 0, QStringLiteral("QNX 6 volume"), {}};
    if (Qnx4Module::hasPrefix(data))
        return {ModuleFormat::QNX4, 0, QStringLiteral("QNX 4 volume"), {}};
    if (SysvBfsModule::hasPrefix(data))
        return {ModuleFormat::SYSV_BFS, 0, QStringLiteral("System V BFS volume"), {}};
    if (BeFsModule::hasPrefix(data))
        return {ModuleFormat::BEFS, 0, QStringLiteral("BeOS Be File System volume"), {}};
    if (ReFsModule::hasPrefix(data))
        return {ModuleFormat::REFS, 0, QStringLiteral("Microsoft ReFS volume"), {}};
    if (fs::hasAmigaRdbPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                              std::size_t(data.size())))
        return {ModuleFormat::RAW_DISK, 0, QStringLiteral("Amiga RDB disk image"), {}};
    if (RomFsModule::hasPrefix(data))
        return {ModuleFormat::ROMFS, 0, QStringLiteral("ROMFS volume"), {}};
    if (ErofsModule::hasPrefix(data))
        return {ModuleFormat::Erofs, 0, QStringLiteral("EROFS volume"), {}};
    if (F2fsModule::hasPrefix(data))
        return {ModuleFormat::F2FS, 0, QStringLiteral("F2FS volume"), {}};
    if (Dc42Module::hasPrefix(data))
        return {ModuleFormat::DC42, 0, QStringLiteral("Apple Disk Copy 4.2"), {}};
    if (DartModule::hasPrefix(data))
        return {ModuleFormat::DART, 0, QStringLiteral("Apple DART disk image"), {}};
    if (TwoImgModule::hasPrefix(data))
        return {ModuleFormat::TWOIMG, 0, QStringLiteral("Apple II 2IMG disk image"), {}};
    if (MinixModule::hasPrefix(data))
        return {ModuleFormat::MINIX, 0, QStringLiteral("MINIX volume"), {}};
    if (ProDosModule::hasPrefix(data))
        return {ModuleFormat::PRODOS, 0, QStringLiteral("ProDOS volume"), {}};
    if (PascalModule::hasPrefix(data))
        return {ModuleFormat::PASCAL, 0, QStringLiteral("Apple Pascal volume"), {}};
    if (AppleDosModule::hasPrefix(data))
        return {ModuleFormat::APPLE_DOS, 0, QStringLiteral("Apple DOS volume"), {}};
    if (WatfordDfsModule::hasPrefix(data))
        return {ModuleFormat::WATFORD_DFS, 0, QStringLiteral("Watford DFS volume"), {}};
    if (AcornDfsModule::hasPrefix(data))
        return {ModuleFormat::ACORN_DFS, 0, QStringLiteral("Acorn DFS volume"), {}};
    if (AdfsModule::hasPrefix(data))
        return {ModuleFormat::ADFS, 0, QStringLiteral("Acorn ADFS volume"), {}};
    if (JffsModule::hasPrefix(data))
        return {ModuleFormat::JFFS, 0, QStringLiteral("JFFS volume"), {}};
    if (Jffs2Module::hasPrefix(data))
        return {ModuleFormat::JFFS2, 0, QStringLiteral("JFFS2 volume"), {}};
    if (LittleFsModule::hasHeader(data))
        return {ModuleFormat::LITTLEFS, 0, QStringLiteral("LittleFS volume"), {}};
    if (SymbianSisModule::hasHeader(data))
        return {ModuleFormat::SYMBIAN_SIS, 0, QStringLiteral("Symbian installation package"), {}};
    if (VbkModule::hasHeader(data))
        return {ModuleFormat::VEEAM_VBK, 0, QStringLiteral("Veeam full backup (VBK)"), {}};
    if (Sims3PackModule::hasHeader(data))
        return {ModuleFormat::SIMS3PACK, 0, QStringLiteral("The Sims 3 package"), {}};
    if (UefiFirmwareVolumeModule::hasHeader(data))
        return {ModuleFormat::UEFI_FIRMWARE_VOLUME, 0, QStringLiteral("UEFI firmware volume"), {}};
    if (ElfFirmwareModule::hasHeader(data))
        return {ModuleFormat::ELF_FIRMWARE, 0, QStringLiteral("ELF firmware image"), {}};
    if (Sbl1Module::hasHeader(data))
        return {ModuleFormat::SBL1, 0, QStringLiteral("Qualcomm SBL1 boot image"), {}};
    if (PeaModule::hasHeader(data))
        return {ModuleFormat::PEA, 0, QStringLiteral("PEA archive"), {}};
    if (data.startsWith(QByteArrayLiteral("IsZ!")))
        return {ModuleFormat::ISZ, 0, QStringLiteral("UltraISO compressed ISO image"), {}};
    if (data.startsWith(QByteArrayLiteral("CISO")) || data.startsWith(QByteArrayLiteral("ZISO")))
        return {data.startsWith(QByteArrayLiteral("ZISO")) ? ModuleFormat::ZSO : ModuleFormat::CSO,
                0, QStringLiteral("Compressed ISO image"), {}};
    if (data.startsWith(QByteArray("DAX\0", 4)))
        return {ModuleFormat::DAX, 0, QStringLiteral("DAX compressed ISO image"), {}};
    if (data.startsWith(QByteArrayLiteral("DAA")))
        return {ModuleFormat::DAA, 0, QStringLiteral("PowerISO Direct Access Archive"), {}};
    if (data.startsWith(QByteArrayLiteral("EGGA")))
        return {ModuleFormat::EGG, 0, QStringLiteral("EGG archive"), {}};
    if (data.size() >= 8 && data.startsWith(QByteArrayLiteral("ALZ\x01")) && data.at(7) == 0)
        return {ModuleFormat::ALZ, 0, QStringLiteral("ALZ archive"), {}};
    const int aceHeader = findAceMainHeader(data);
    if (aceHeader >= 0)
        return {ModuleFormat::ACE, quint32(aceHeader), QStringLiteral("ACE archive"), {}};
    if (ZpaqModule::hasHeader(data))
        return {ModuleFormat::ZPAQ, 0, QStringLiteral("ZPAQ archive"), {}};
    if (data.size() >= 24 && data.startsWith("XDBF"))
        return {ModuleFormat::XDBF, 0, QStringLiteral("Xbox 360 Database (XDBF/GPD)"), {}};
    if (data.startsWith("NUP\x01"))
        return {ModuleFormat::NUP, 0, QStringLiteral("Nintendo Switch NUP container"), {}};
    if (data.size() >= 32 && data.startsWith("DXBC"))
        return {ModuleFormat::DXBC, 0, QStringLiteral("DirectX Shader Container"), {}};
    if (data.size() >= 10 && data.startsWith("XNB") &&
        (uchar(data[4]) == 4 || uchar(data[4]) == 5) &&
        (uchar(data[5]) & ~0xc1u) == 0 && (uchar(data[5]) & 0xc0u) != 0xc0u)
        return {ModuleFormat::XNB, 0, QStringLiteral("XNA / MonoGame compiled content"), {}};
    if (data.size() >= 4 &&
        static_cast<unsigned char>(data[0]) == 0x3a &&
        static_cast<unsigned char>(data[1]) == 0xff &&
        static_cast<unsigned char>(data[2]) == 0x26 &&
        static_cast<unsigned char>(data[3]) == 0xed)
        return {ModuleFormat::ANDROID_SPARSE, 0,
                QStringLiteral("Android sparse disk image"), {}};
    const auto* raw = reinterpret_cast<const std::uint8_t*>(data.constData());
    if (fs::AndroidSuperStore::detect(raw, static_cast<std::size_t>(data.size())))
        return {ModuleFormat::ANDROID_SUPER, 0,
                QStringLiteral("Android dynamic-partition super image"), {}};
    if (fs::UfsReader::detect(
            reinterpret_cast<const std::uint8_t*>(data.constData()),
            static_cast<std::size_t>(data.size())))
        return {ModuleFormat::UFS, 0, QStringLiteral("Unix File System (UFS)"), {}};
    if (data.size() >= 28) {
        const quint32 offset = nsisHeaderOffset(data);
        if (offset != std::numeric_limits<quint32>::max())
            return {ModuleFormat::NSIS, offset,
                    QStringLiteral("Nullsoft Scriptable Install System installer"), {}};
    }
    if (data.size() >= 4 && data.startsWith("ITSF"))
        return {ModuleFormat::CHM, 0, QStringLiteral("Microsoft Compiled HTML Help (CHM)"), {}};
    if (hasCramFsHeader(data))
        return {ModuleFormat::CRAMFS, 0, QStringLiteral("CramFS image"), {}};
    if (data.size() >= 4 && std::memcmp(data.constData(), "\xED\xAB\xEE\xDB", 4) == 0)
        return {ModuleFormat::RPM, 0, QStringLiteral("RPM package"), {}};
    if (data.startsWith("xar!"))
        return {ModuleFormat::XAR, 0, QStringLiteral("XAR archive"), {}};
    if (hasArjHeader(data))
        return {ModuleFormat::ARJ, 0, QStringLiteral("ARJ archive"), {}};
    const int arjOffset = findArjHeader(data, 16 * 1024 * 1024);
    if (arjOffset >= 0)
        return {ModuleFormat::ARJ, quint32(arjOffset),
                QStringLiteral("ARJ self-extracting archive"), {}};
    const ModuleFormatInfo optical = detectOpticalBuffer(data);
    if (optical.format != ModuleFormat::Unknown)
        return optical;
    const QByteArray rar5Marker("Rar!\x1a\x07\x01\x00", 8);
    const qsizetype rar5Offset = data.left(qMin<qsizetype>(
        data.size(), qsizetype(1024 * 1024 + 8))).indexOf(rar5Marker);
    if (rar5Offset >= 0)
        return {ModuleFormat::RAR5, quint32(rar5Offset), QStringLiteral("RAR5 archive"), {}};
    const QByteArray rarMarker("Rar!\x1a\x07\x00", 7);
    const qsizetype rarOffset = data.left(qMin<qsizetype>(
        data.size(), qsizetype(1024 * 1024 + 7))).indexOf(rarMarker);
    if (rarOffset >= 0)
        return {ModuleFormat::RAR4, quint32(rarOffset), QStringLiteral("RAR4 archive"), {}};

    if (data.size() >= 6 && data[0] == '7' && data[1] == 'z' &&
        static_cast<unsigned char>(data[2]) == 0xBC &&
        static_cast<unsigned char>(data[3]) == 0xAF && data[4] == '\'' &&
        static_cast<unsigned char>(data[5]) == 0x1C)
        return {ModuleFormat::SEVEN_ZIP, 0, QStringLiteral("7-Zip archive"), {}};

    if (data.size() >= 4 && static_cast<unsigned char>(data[0]) == 0x77 &&
        static_cast<unsigned char>(data[1]) == 0x04 &&
        static_cast<unsigned char>(data[2]) == 0x02 &&
        static_cast<unsigned char>(data[3]) == 0xBE)
        return {ModuleFormat::WPI, 0, QStringLiteral("OS/2 WarpIN package"), {}};

    if (data.size() >= 4 && data.startsWith(QByteArrayLiteral("PACK")))
        return {ModuleFormat::QUAKE_PAK, 0, QStringLiteral("Quake PAK archive"), {}};
    if (data.size() >= 4 && data.left(4) == QByteArray::fromHex("42480507"))
        return {ModuleFormat::BLAKHOLE, 0, QStringLiteral("BlakHole archive"), {}};
    if (NarcModule::hasHeader(data))
        return {ModuleFormat::NARC, 0, QStringLiteral("Nintendo DS NARC archive"), {}};

    if (hasLzipHeader(data))
        return {ModuleFormat::LZIP, 0, QStringLiteral("Lzip compressed stream"), {}};

    if (hasZstdHeader(data))
        return {ModuleFormat::ZSTD, 0, QStringLiteral("Zstandard compressed stream"), {}};

    if (hasLz4Header(data))
        return {ModuleFormat::LZ4, 0, QStringLiteral("LZ4 compressed stream"), {}};

    if (AppleForkModule::hasHeader(data))
        return {ModuleFormat::APPLE_SINGLE, 0, QStringLiteral("AppleSingle file"), {}};
    if (AppleForkModule::hasDoubleHeader(data))
        return {ModuleFormat::APPLE_DOUBLE, 0, QStringLiteral("AppleDouble header file"), {}};
    if (MacBinaryModule::hasHeader(data))
        return {ModuleFormat::MAC_BINARY, 0, QStringLiteral("MacBinary file"), {}};
    if (BinHexModule::hasHeader(data))
        return {ModuleFormat::BINHEX, 0, QStringLiteral("BinHex 4.0 file"), {}};

    if (ResourceForkModule::hasHeader(data))
        return {ModuleFormat::MAC_RESOURCE_FORK, 0, QStringLiteral("Apple resource fork"), {}};

    if (data.size() >= 3 && uchar(data.at(0)) == 0x1F &&
        uchar(data.at(1)) == 0x8B && uchar(data.at(2)) == 8)
        return {ModuleFormat::GZIP, 0, QStringLiteral("GZIP compressed stream"), {}};

    if (data.size() >= 4 && data.startsWith("BZh") && data.at(3) >= '1' && data.at(3) <= '9')
        return {ModuleFormat::BZIP2, 0, QStringLiteral("BZIP2 compressed stream"), {}};

    if (data.size() >= 6 && std::memcmp(data.constData(), "\xFD" "7zXZ\0", 6) == 0)
        return {ModuleFormat::XZ, 0, QStringLiteral("XZ compressed stream"), {}};

    if (data.size() >= 8 && data.startsWith("!<arch>\n"))
        return {ModuleFormat::AR, 0, QStringLiteral("Unix ar archive"), {}};

    if (data.size() >= 6 && (data.startsWith("070701") || data.startsWith("070702") ||
        data.startsWith("070707") || data.startsWith("070727") ||
        data.startsWith(QByteArray::fromHex("c771")) ||
        data.startsWith(QByteArray::fromHex("71c7"))))
        return {ModuleFormat::CPIO, 0, QStringLiteral("CPIO archive"), {}};

    if (data.size() >= 3 && uchar(data.at(0)) == 0x1f && uchar(data.at(1)) == 0x9d)
        return {ModuleFormat::UNIX_COMPRESS, 0, QStringLiteral("Unix compress (.Z) stream"), {}};

    if (XxencodeModule::hasHeader(data))
        return {ModuleFormat::XXE, 0, QStringLiteral("XXencoded file"), {}};

    if (UuencodeModule::hasHeader(data))
        return {ModuleFormat::UUE, 0, QStringLiteral("UUencoded file"), {}};
    if (Ascii85Module::hasHeader(data))
        return {ModuleFormat::ASCII85, 0, QStringLiteral("Adobe ASCII85 encoded data"), {}};
    if (BtoaModule::hasHeader(data))
        return {ModuleFormat::BTOA, 0, QStringLiteral("btoa encoded data"), {}};
    if (YencModule::hasHeader(data))
        return {ModuleFormat::YENC, 0, QStringLiteral("yEnc encoded data"), {}};

    if (IhexModule::hasHeader(data))
        return {ModuleFormat::INTEL_HEX, 0, QStringLiteral("Intel HEX firmware"), {}};
    if (SrecModule::hasHeader(data))
        return {ModuleFormat::MOTOROLA_SREC, 0, QStringLiteral("Motorola S-Record firmware"), {}};
    if (TiTxtModule::hasHeader(data))
        return {ModuleFormat::TI_TXT, 0, QStringLiteral("TI-TXT firmware"), {}};
    if (TekHexModule::hasHeader(data))
        return {ModuleFormat::TEKTRONIX_HEX, 0,
                QStringLiteral("Tektronix Extended HEX firmware"), {}};

    if (LhaModule::hasHeader(data))
        return {ModuleFormat::LHA, 0, QStringLiteral("LHA / LZH archive"), {}};

    if (MsgModule::hasDirectoryMarkers(data))
        return {ModuleFormat::MSG, 0, QStringLiteral("Microsoft Outlook MSG message"), {}};
    if (data.startsWith("EXPH") || data.startsWith("EXSH"))
        return {ModuleFormat::EAPPX, 0, QStringLiteral("Encrypted AppX/MSIX package"), {}};
    if (data.startsWith("EXBH"))
        return {ModuleFormat::EAPPXBUNDLE, 0, QStringLiteral("Encrypted AppX/MSIX bundle"), {}};

    if (AsarModule::isHeader(data))
        return {ModuleFormat::ASAR, 0, QStringLiteral("Electron ASAR archive"), {}};

    if (data.size() >= 52 && data.startsWith("TAPE") && readLe64(data, 20) == 0)
        return {ModuleFormat::MTF, 0, QStringLiteral("Microsoft Tape Format / NTBackup BKF"), {}};

    if (data.startsWith("IWAD") || data.startsWith("PWAD") ||
        data.startsWith("WAD2") || data.startsWith("WAD3"))
        return {ModuleFormat::WAD, 0, QStringLiteral("WAD archive"), {}};

    if (hasPs3PupMagic(data))
        return {ModuleFormat::PS3_PUP, 0,
                QStringLiteral("PlayStation 3 Update Package (PUP)"), {}};
    const qint64 ps2RomdirOffset = findPs2Romdir(data);
    if (ps2RomdirOffset >= 0)
        return {ModuleFormat::PS2_ROMDIR, quint32(ps2RomdirOffset),
                QStringLiteral("PlayStation 2 ROMDIR / IOPRP image"), {}};
    if (isPlayReadyXapHeader(data))
        return {ModuleFormat::XAP, 0,
                QStringLiteral("Windows Phone XAP (PlayReady encrypted)"), {}};
    if (data.size() >= 16 && std::memcmp(data.constData() + 4, "SignedImage ", 12) == 0)
        return {ModuleFormat::FFU, 0, QStringLiteral("Microsoft Full Flash Update (FFU)"), {}};

    if (data.size() >= 31 && std::memcmp(data.constData(), "FSF\0", 4) == 0 &&
        readBe16(data, 20) == 1 && readBe16(data, 22) >= 15 &&
        readBe16(data, 24) == 1 && quint8(data.at(30)) > 0)
        return {ModuleFormat::SIEMENS_FSF, 0,
                QStringLiteral("Siemens FSF Windows CE flash-file archive"), {}};

    if (isSiemensFwfHeader(data))
        return {ModuleFormat::SIEMENS_FWF, 0,
                QStringLiteral("Siemens FWF OMS firmware archive"), {}};

    if (isSiemensAdonisFlatHeader(data))
        return {ModuleFormat::SIEMENS_ADONIS, 0,
                QStringLiteral("Siemens ADONIS / SMART_OS flat ARM image"), {}};

    if (DotNetResourcesModule::hasCandidateHeader(data))
        return {ModuleFormat::DOTNET_RESOURCES, 0, QStringLiteral(".NET binary resources"), {}};
    if (isResxDocument(data))
        return {ModuleFormat::RESX, 0, QStringLiteral(".NET XML resource (RESX)"), {}};

    if (isWindowsCeRomHeader(data))
        return {ModuleFormat::WINCE_ROM, 0, QStringLiteral("Windows CE ROM / IMGFS"), {}};

    if (data.size() >= 8 && data.left(8) == QByteArray("SZDD\x88\xF0\x27\x33", 8))
        return {ModuleFormat::SZDD, 0, QStringLiteral("Microsoft Compress SZDD archive"), {}};
    if (data.size() >= 8 && data.left(8) == QByteArray("KWAJ\x88\xF0\x27\xD1", 8))
        return {ModuleFormat::KWAJ, 0, QStringLiteral("Microsoft KWAJ compressed file"), {}};
    if (data.size() >= 8 && data.left(8) == QByteArray("AFCWGPSM", 8))
        return {ModuleFormat::XBCOMPRESS, 0, QStringLiteral("Microsoft XBCOMPRESS file"), {}};

    if (data.size() >= 12 && data.startsWith("DOS") &&
        (static_cast<unsigned char>(data[3]) & 0xF8) == 0) {
        const std::uint32_t root = readBe32(data, 8);
        if (root == 0 || root >= 880)
            return {ModuleFormat::FLOPPY_IMAGE, 0,
                    QStringLiteral("Amiga ADF floppy image"), {}};
    }
    if (isZipHeader(data))
        return {ModuleFormat::ZIP, 0, QStringLiteral("ZIP archive"), {}};

    if (isTarHeader(data))
        return {ModuleFormat::TAR, 0, QStringLiteral("TAR archive"), {}};

    if (data.size() >= 4 && std::memcmp(data.constData(), "MSCF", 4) == 0)
        return {ModuleFormat::CAB, 0, QStringLiteral("Microsoft Cabinet (CAB) archive"), {}};

    if (data.size() >= 8 && std::memcmp(data.constData(), "MSWIM\0\0\0", 8) == 0)
        return {ModuleFormat::WIM, 0, QStringLiteral("Windows Imaging (WIM) image"), {}};

    if (hasTibLegacyHeader(data)) return {ModuleFormat::TIB, 0, QStringLiteral("Acronis TIB backup"), {}};
    if (hasTibxHeader(data)) return {ModuleFormat::TIBX, 0, QStringLiteral("Acronis TIBX backup"), {}};

    if (data.size() >= 4 && std::memcmp(data.constData(), "KDMV", 4) == 0)
        return {ModuleFormat::VMDK, 0, QStringLiteral("VMware Virtual Disk (VMDK)"), {}};

    if (data.size() >= 8 && std::memcmp(data.constData(), "conectix", 8) == 0)
        return {ModuleFormat::VHD, 0, QStringLiteral("Microsoft Virtual Hard Disk (VHD)"), {}};

    if (data.size() >= 72 && readLe32(data, 64) == 0xBEDA107FU)
        return {ModuleFormat::VDI, 0, QStringLiteral("VirtualBox Disk Image (VDI)"), {}};

    if (data.size() >= 4 && std::memcmp(data.constData(), "QED\0", 4) == 0)
        return {ModuleFormat::QED, 0, QStringLiteral("QEMU Enhanced Disk (QED)"), {}};
    if (data.size() >= 8 && (data.startsWith("OOOM") || data.startsWith("MOOO")) &&
        (readBe32(data, 4) == 1 || readBe32(data, 4) == 2 || readBe32(data, 4) == 3 ||
         (data.startsWith("MOOO") && readLe32(data, 4) == 1)))
        return {ModuleFormat::COW, 0, QStringLiteral("Legacy QEMU / UML COW disk"), {}};
    if ((data.size() >= 256 && readLe32(data, 0) == 0x02468ACEU &&
         (readLe32(data, 4) == 1 || readLe32(data, 4) == 2)) ||
        (data.size() >= 40 && data.startsWith("Bochs Virtual HD Image") && data[22] == 0 &&
         data.mid(32, 8) == QByteArray("Redolog\0", 8)))
        return {ModuleFormat::BOCHS, 0, QStringLiteral("Bochs disk image"), {}};

    if (data.size() >= 8 &&
        static_cast<unsigned char>(data[0]) == 0x51 &&
        static_cast<unsigned char>(data[1]) == 0x46 &&
        static_cast<unsigned char>(data[2]) == 0x49 &&
        static_cast<unsigned char>(data[3]) == 0xFB) {
        const quint32 version =
            (quint32(static_cast<unsigned char>(data[4])) << 24) |
            (quint32(static_cast<unsigned char>(data[5])) << 16) |
            (quint32(static_cast<unsigned char>(data[6])) << 8) |
            quint32(static_cast<unsigned char>(data[7]));
        if (version >= 1 && version <= 3)
            return {version == 1 ? ModuleFormat::QCOW : ModuleFormat::QCOW2, 0,
                    version == 1 ? QStringLiteral("QEMU Copy-On-Write image (QCOW)")
                                 : QStringLiteral("QEMU Copy-On-Write image (QCOW2)"), {}};
    }

    if (data.size() >= 8 && std::memcmp(data.constData(), "vhdxfile", 8) == 0)
        return {ModuleFormat::VHDX, 0, QStringLiteral("Microsoft Virtual Hard Disk v2 (VHDX)"), {}};

    if (data.size() >= 8 && std::memcmp(data.constData(), "$SDI0001", 8) == 0)
        return {ModuleFormat::SDI, 0, QStringLiteral("System Deployment Image (SDI)"), {}};

    if (data.size() >= 512 && std::memcmp(data.constData(), "ova.xml", 7) == 0)
        return {ModuleFormat::XVA, 0, QStringLiteral("Xen Virtual Appliance (XVA)"), {}};

    if (data.size() >= 4096 &&
        (std::memcmp(data.constData() + 4096 - 10, "SWAP-SPACE", 10) == 0 ||
         std::memcmp(data.constData() + 4096 - 10, "SWAPSPACE2", 10) == 0))
        return {ModuleFormat::SWAP, 0, QStringLiteral("Linux swap"), {}};

    if (data.size() >= 4 * 512) {
        for (int i = 0; i < 4; ++i) {
            const char* sector = data.constData() + i * 512;
            if (std::memcmp(sector, "LABELONE", 8) == 0 &&
                std::memcmp(sector + 0x18, "LVM2 001", 8) == 0)
                return {ModuleFormat::LVM, 0, QStringLiteral("Linux LVM2 physical volume"), {}};
        }
    }

    if (isOs2EaList(data))
        return {ModuleFormat::OS2_EA, 0, QStringLiteral("OS/2 extended attribute list (FEALIST)"), {}};

    const ModuleFormatInfo direct = directOs2Executable(data);
    if (direct.format != ModuleFormat::Unknown) return direct;

    if (data.size() >= 72 && readLe32(data, 64) == 0xBEDA107FU)
        return {ModuleFormat::VDI, 0,
                QStringLiteral("VirtualBox Disk Image (VDI)"), {}};

    const qsizetype earlyJfsSuperOffsets[] = {0x8000, 0xF000};
    for (qsizetype superOffset : earlyJfsSuperOffsets) {
        if (data.size() < superOffset + 80 ||
            std::memcmp(data.constData() + superOffset, "J2FS", 4) != 0)
            continue;
        const auto* sb = reinterpret_cast<const unsigned char*>(data.constData() + superOffset);
        const quint32 version = (quint32(sb[4]) << 24) | (quint32(sb[5]) << 16) |
                                (quint32(sb[6]) << 8) | sb[7];
        const quint32 blockSize = (quint32(sb[64]) << 24) | (quint32(sb[65]) << 16) |
                                  (quint32(sb[66]) << 8) | sb[67];
        if (version == 2 && blockSize >= 512 && blockSize <= 4096 &&
            (blockSize & (blockSize - 1)) == 0)
            return {ModuleFormat::JFS2, 0, QStringLiteral("AIX JFS2 volume"), {}};
    }
    for (qsizetype superOffset : earlyJfsSuperOffsets) {
        if (data.size() < superOffset + 24 ||
            std::memcmp(data.constData() + superOffset, "JFS1", 4) != 0)
            continue;
        const quint32 version = readLe32(data, superOffset + 4);
        const quint32 blockSize = readLe32(data, superOffset + 16);
        const quint16 blockShift = readLe16(data, superOffset + 20);
        if (!hasAuthoritativeOs2Layout(data, data.size()) &&
            (version == 1 || version == 2) && blockSize >= 512 && blockSize <= 4096 &&
            (blockSize & (blockSize - 1)) == 0 && blockShift >= 9 && blockShift <= 12 &&
            (quint32(1) << blockShift) == blockSize)
            return {ModuleFormat::JFS, 0, QStringLiteral("IBM Journaled File System (JFS) volume"), {}};
    }

    if (data.size() >= 512 &&
        (looksPartitionedRawDisk(data, data.size()) ||
         fs::hasMbrOrGptPartitionTable(std::make_shared<fs::MemoryStore>(
             reinterpret_cast<const std::uint8_t*>(data.constData()),
             std::size_t(data.size()))) ||
         hasAuthoritativeOs2Layout(data, data.size()) ||
         hasRecoverableJfsPartition(data, data.size())))
        return {ModuleFormat::RAW_DISK, 0, QStringLiteral("Raw disk image"), {}};

    if (looksApplePartitionMap(data))
        return {ModuleFormat::RAW_DISK, 0, QStringLiteral("Raw Apple Partition Map disk image"), {}};

    if (looksLinuxRaidSuperblock(data, 0, 1) ||
        looksLinuxRaidSuperblock(data, 4096, 2))
        return {ModuleFormat::LINUX_RAID, 0, QStringLiteral("Linux MD RAID member"), {}};

    if (data.size() >= 0xc00 + 8 && std::memcmp(data.constData() + 0xc00, "PRIVHEAD", 8) == 0)
        return {ModuleFormat::DYNAMIC_DISK, 0, QStringLiteral("Windows Dynamic Disk (LDM)"), {}};

    if (data.size() >= 4) {
        const auto* p = reinterpret_cast<const unsigned char*>(data.constData());
        if (p[0] == 0xA5 && p[1] == 0x96 &&
            ((p[2] == 0x0A && p[3] == 0x00) || (p[2] == 0x0A && p[3] == 0x0A) ||
             (p[2] == 0x00 && p[3] == 0x14) || (p[2] == 0x14 && p[3] == 0x0A) ||
             (p[2] == 0xFF && p[3] == 0xFF) || (p[2] == 0xFE && p[3] == 0xFF) ||
             (p[2] == 0xFD && p[3] == 0xFF)))
            return {ModuleFormat::OS2_PACK, 0, QStringLiteral("IBM/Microsoft OS/2 PACK/PACK2 archive"), {}};
        const QByteArray magic = data.left(4);
        if (magic == QByteArrayLiteral("XBEH")) return {ModuleFormat::XBE, 0, QStringLiteral("Original Xbox Executable (XBE)"), {}};
        if (magic == QByteArrayLiteral("XEX1") || magic == QByteArrayLiteral("XEX2")) return {ModuleFormat::XEX, 0, QStringLiteral("Xbox 360 Executable (XEX)"), {}};
        if (magic == QByteArrayLiteral("XUIZ")) return {ModuleFormat::XUIZ, 0, QStringLiteral("Xbox 360 XUIZ archive"), {}};
        if (magic == QByteArrayLiteral("LIVE") || magic == QByteArrayLiteral("PIRS")) return {ModuleFormat::LIVE_PIRS, 0, QStringLiteral("Xbox 360 STFS LIVE/PIRS container"), {}};
        if (magic == QByteArrayLiteral("CON ")) return {ModuleFormat::CON, 0, QStringLiteral("Xbox 360 STFS CON container"), {}};
    }

    if (readLe16(data, 0) == 0x5A4D && data.size() >= 0x40) {
        const quint32 nh = readLe32(data, 0x3C);
        if (nh + 2 <= quint32(data.size())) {
            const quint16 sig = readLe16(data, nh);
            if (sig == 0x454E) return {ModuleFormat::NE, nh, QStringLiteral("New Executable (NE)"), {}};
            if (sig == 0x454C) return {ModuleFormat::LE, nh, QStringLiteral("Linear Executable (LE)"), {}};
            if (sig == 0x584C) return {ModuleFormat::LX, nh, QStringLiteral("Linear Executable (LX)"), {}};
            if (nh + 4 <= quint32(data.size()) && readLe32(data, nh) == 0x00004550)
                return {ModuleFormat::PE, nh, QStringLiteral("Portable Executable (PE)"), {}};
        }
        return {ModuleFormat::DosMZ, nh, QStringLiteral("DOS MZ executable"), {}};
    }

    // ext2/3/4 superblock magic 0xEF53 at offset 0x438.
    if (data.size() >= 0x438 + 2 &&
        static_cast<unsigned char>(data[0x438]) == 0x53 &&
        static_cast<unsigned char>(data[0x439]) == 0xEF)
        return {ModuleFormat::EXT, 0, QStringLiteral("ext2/ext3/ext4 volume"), {}};

    if (data.size() >= 0x10040 + 8 &&
        std::memcmp(data.constData() + 0x10040, "_BHRfS_M", 8) == 0)
        return {ModuleFormat::BTRFS, 0, QStringLiteral("Btrfs volume"), {}};

    const qsizetype jfsSuperOffsets[] = {0x8000, 0xF000};
    for (qsizetype superOffset : jfsSuperOffsets) {
        if (data.size() < superOffset + 80 ||
            std::memcmp(data.constData() + superOffset, "J2FS", 4) != 0)
            continue;
        const auto* sb = reinterpret_cast<const unsigned char*>(data.constData() + superOffset);
        const quint32 version = (quint32(sb[4]) << 24) | (quint32(sb[5]) << 16) |
                                (quint32(sb[6]) << 8) | sb[7];
        const quint32 blockSize = (quint32(sb[64]) << 24) | (quint32(sb[65]) << 16) |
                                  (quint32(sb[66]) << 8) | sb[67];
        if (version == 2 && blockSize >= 512 && blockSize <= 4096 &&
            (blockSize & (blockSize - 1)) == 0)
            return {ModuleFormat::JFS2, 0, QStringLiteral("AIX JFS2 volume"), {}};
    }
    for (qsizetype superOffset : jfsSuperOffsets) {
        if (data.size() < superOffset + 24 ||
            std::memcmp(data.constData() + superOffset, "JFS1", 4) != 0)
            continue;
        const quint32 version = readLe32(data, superOffset + 4);
        const quint32 blockSize = readLe32(data, superOffset + 16);
        const quint16 blockShift = readLe16(data, superOffset + 20);
        if ((version == 1 || version == 2) && blockSize >= 512 && blockSize <= 4096 &&
            (blockSize & (blockSize - 1)) == 0 && blockShift >= 9 && blockShift <= 12 &&
            (quint32(1) << blockShift) == blockSize)
            return {ModuleFormat::JFS, 0, QStringLiteral("IBM Journaled File System (JFS) volume"), {}};
    }

    if (data.size() >= 17 * 512 &&
        readLe32(data, 16 * 512) == 0xF995E849U &&
        readLe32(data, 16 * 512 + 4) == 0xFA53E9C5U &&
        readLe32(data, 16 * 512 + 12) >= 18 &&
        readLe32(data, 16 * 512 + 16) >= 20)
        return {ModuleFormat::HPFS, 0, QStringLiteral("IBM/Microsoft HPFS volume"), {}};

    if (data.size() >= 4 && std::memcmp(data.constData(), "XFSB", 4) == 0)
        return {ModuleFormat::XFS, 0, QStringLiteral("XFS volume"), {}};

    if (data.size() >= 4 && std::memcmp(data.constData(), "hsqs", 4) == 0)
        return {ModuleFormat::SQUASHFS, 0, QStringLiteral("SquashFS image"), {}};

    if (data.size() >= 1026) {
        const quint16 hfsSig = (quint16(quint8(data[1024])) << 8) | quint16(quint8(data[1025]));
        if (hfsSig == 0x482b)
            return {ModuleFormat::HFSPLUS, 0, QStringLiteral("HFS+ volume"), {}};
        if (hfsSig == 0x4858)
            return {ModuleFormat::HFSPLUS, 0, QStringLiteral("HFSX volume"), {}};
    }
    if (fs::HfsPlusReader::hasWrapperPrefix(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())))
        return {ModuleFormat::HFSPLUS, 0, QStringLiteral("HFS+ volume in HFS wrapper"), {}};
    if (HfsModule::hasPrefix(data))
        return {ModuleFormat::HFS, 0, QStringLiteral("Macintosh HFS volume"), {}};
    if (MfsModule::hasPrefix(data))
        return {ModuleFormat::MFS, 0, QStringLiteral("Macintosh MFS volume"), {}};

    // NTFS boot sector: "NTFS    " OEM name at offset 3 plus the 0x55AA signature.
    if (data.size() >= 512 &&
        static_cast<unsigned char>(data[510]) == 0x55 &&
        static_cast<unsigned char>(data[511]) == 0xAA &&
        std::memcmp(data.constData() + 3, "NTFS    ", 8) == 0)
        return {ModuleFormat::NTFS, 0, QStringLiteral("Microsoft NTFS volume"), {}};

    // exFAT boot sector: "EXFAT   " OEM name at offset 3 plus the 0x55AA signature.
    if (data.size() >= 512 &&
        std::memcmp(data.constData(), "regf", 4) == 0)
        return {ModuleFormat::REGISTRY, 0, QStringLiteral("Windows Registry hive"), {}};

    if (data.size() >= 512 &&
        static_cast<unsigned char>(data[510]) == 0x55 &&
        static_cast<unsigned char>(data[511]) == 0xAA &&
        std::memcmp(data.constData() + 3, "EXFAT   ", 8) == 0)
        return {ModuleFormat::EXFAT, 0, QStringLiteral("Microsoft exFAT volume"), {}};

    // FAT labels are optional; a valid BPB also identifies the volume.
    if (data.size() >= 512 &&
        static_cast<unsigned char>(data[510]) == 0x55 &&
        static_cast<unsigned char>(data[511]) == 0xAA &&
        ((data.size() >= 57 && std::memcmp(data.constData() + 54, "FAT", 3) == 0) ||
         (data.size() >= 85 && std::memcmp(data.constData() + 82, "FAT", 3) == 0) ||
         hasFatBpb(data)))
        return {ModuleFormat::FAT, 0, QStringLiteral("FAT volume"), {}};

    if (data.size() >= 12 && data.startsWith("DOS") &&
        (static_cast<unsigned char>(data[3]) & 0xF8) == 0) {
        const std::uint32_t root =
            (std::uint32_t(static_cast<unsigned char>(data[8])) << 24) |
            (std::uint32_t(static_cast<unsigned char>(data[9])) << 16) |
            (std::uint32_t(static_cast<unsigned char>(data[10])) << 8) |
            std::uint32_t(static_cast<unsigned char>(data[11]));
        if (root == 0 || root >= 880)
            return {ModuleFormat::FLOPPY_IMAGE, 0, QStringLiteral("Amiga ADF floppy image"), {}};
    }

    return {ModuleFormat::Unknown, 0, {}, QStringLiteral("No recognised header")};
}

ModuleFormatInfo ModuleFormatDetector::detectNestedBuffer(const QByteArray& data)
{
    if (DmsModule::hasPrefix(data))
        return {ModuleFormat::AMIGA_DMS, 0, QStringLiteral("Amiga DiskMasher archive"), {}};
    if (data.startsWith(QByteArray("DAX\0", 4)))
        return {ModuleFormat::DAX, 0, QStringLiteral("DAX compressed ISO image"), {}};
    if (data.startsWith(QByteArrayLiteral("CISO")) || data.startsWith(QByteArrayLiteral("ZISO")))
        return {data.startsWith(QByteArrayLiteral("ZISO")) ? ModuleFormat::ZSO : ModuleFormat::CSO,
                0, QStringLiteral("Compressed ISO image"), {}};
    if (fs::hasNhdPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())))
        return {ModuleFormat::NHD, 0, QStringLiteral("T98-Next NHD disk image"), {}};
    if (fs::hasHdxPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())))
        return {ModuleFormat::HDX, 0, QStringLiteral("86Box HDX disk image"), {}};
    if (data.startsWith("sprs"))
        return {ModuleFormat::SPARSEIMAGE, 0, QStringLiteral("Apple sparseimage disk image"), {}};
    if (fs::hasCloopPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                           std::size_t(data.size())))
        return {ModuleFormat::CLOOP, 0, QStringLiteral("Compressed loop disk image"), {}};
    if (Qnx6Module::hasPrefix(data))
        return {ModuleFormat::QNX6, 0, QStringLiteral("QNX 6 volume"), {}};
    if (Qnx4Module::hasPrefix(data))
        return {ModuleFormat::QNX4, 0, QStringLiteral("QNX 4 volume"), {}};
    if (SysvBfsModule::hasPrefix(data))
        return {ModuleFormat::SYSV_BFS, 0, QStringLiteral("System V BFS volume"), {}};
    if (BeFsModule::hasPrefix(data))
        return {ModuleFormat::BEFS, 0, QStringLiteral("BeOS Be File System volume"), {}};
    if (ReFsModule::hasPrefix(data))
        return {ModuleFormat::REFS, 0, QStringLiteral("Microsoft ReFS volume"), {}};
    if (fs::HfsPlusReader::hasWrapperPrefix(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())))
        return {ModuleFormat::HFSPLUS, 0, QStringLiteral("HFS+ volume in HFS wrapper"), {}};
    if (MfsModule::hasPrefix(data))
        return {ModuleFormat::MFS, 0, QStringLiteral("Macintosh MFS volume"), {}};
    if (HfsModule::hasPrefix(data))
        return {ModuleFormat::HFS, 0, QStringLiteral("Macintosh HFS volume"), {}};
    if (RomFsModule::hasPrefix(data))
        return {ModuleFormat::ROMFS, 0, QStringLiteral("ROMFS volume"), {}};
    if (ErofsModule::hasPrefix(data))
        return {ModuleFormat::Erofs, 0, QStringLiteral("EROFS volume"), {}};
    if (F2fsModule::hasPrefix(data))
        return {ModuleFormat::F2FS, 0, QStringLiteral("F2FS volume"), {}};
    if (Dc42Module::hasPrefix(data))
        return {ModuleFormat::DC42, 0, QStringLiteral("Apple Disk Copy 4.2"), {}};
    if (DartModule::hasPrefix(data))
        return {ModuleFormat::DART, 0, QStringLiteral("Apple DART disk image"), {}};
    if (TwoImgModule::hasPrefix(data))
        return {ModuleFormat::TWOIMG, 0, QStringLiteral("Apple II 2IMG disk image"), {}};
    if (MinixModule::hasPrefix(data))
        return {ModuleFormat::MINIX, 0, QStringLiteral("MINIX volume"), {}};
    if (ProDosModule::hasPrefix(data))
        return {ModuleFormat::PRODOS, 0, QStringLiteral("ProDOS volume"), {}};
    if (PascalModule::hasPrefix(data))
        return {ModuleFormat::PASCAL, 0, QStringLiteral("Apple Pascal volume"), {}};
    if (AppleDosModule::hasPrefix(data))
        return {ModuleFormat::APPLE_DOS, 0, QStringLiteral("Apple DOS volume"), {}};
    if (WatfordDfsModule::hasPrefix(data))
        return {ModuleFormat::WATFORD_DFS, 0, QStringLiteral("Watford DFS volume"), {}};
    if (AcornDfsModule::hasPrefix(data))
        return {ModuleFormat::ACORN_DFS, 0, QStringLiteral("Acorn DFS volume"), {}};
    if (AdfsModule::hasPrefix(data))
        return {ModuleFormat::ADFS, 0, QStringLiteral("Acorn ADFS volume"), {}};
    if (JffsModule::hasPrefix(data))
        return {ModuleFormat::JFFS, 0, QStringLiteral("JFFS volume"), {}};
    if (Jffs2Module::hasPrefix(data))
        return {ModuleFormat::JFFS2, 0, QStringLiteral("JFFS2 volume"), {}};
    if (LittleFsModule::hasHeader(data))
        return {ModuleFormat::LITTLEFS, 0, QStringLiteral("LittleFS volume"), {}};
    if (SymbianSisModule::hasHeader(data))
        return {ModuleFormat::SYMBIAN_SIS, 0, QStringLiteral("Symbian installation package"), {}};
    if (Sims3PackModule::hasHeader(data))
        return {ModuleFormat::SIMS3PACK, 0, QStringLiteral("The Sims 3 package"), {}};
    if (UefiFirmwareVolumeModule::hasHeader(data))
        return {ModuleFormat::UEFI_FIRMWARE_VOLUME, 0, QStringLiteral("UEFI firmware volume"), {}};
    if (ElfFirmwareModule::hasHeader(data))
        return {ModuleFormat::ELF_FIRMWARE, 0, QStringLiteral("ELF firmware image"), {}};
    if (Sbl1Module::hasHeader(data))
        return {ModuleFormat::SBL1, 0, QStringLiteral("Qualcomm SBL1 boot image"), {}};
    if (PeaModule::hasHeader(data))
        return {ModuleFormat::PEA, 0, QStringLiteral("PEA archive"), {}};
    if (data.startsWith(QByteArrayLiteral("EGGA")))
        return {ModuleFormat::EGG, 0, QStringLiteral("EGG archive"), {}};
    if (data.size() >= 8 && data.startsWith(QByteArrayLiteral("ALZ\x01")) && data.at(7) == 0)
        return {ModuleFormat::ALZ, 0, QStringLiteral("ALZ archive"), {}};
    if (ZpaqModule::hasHeader(data))
        return {ModuleFormat::ZPAQ, 0, QStringLiteral("ZPAQ archive"), {}};
    const int aceHeader = findAceMainHeader(data);
    if (aceHeader >= 0)
        return {ModuleFormat::ACE, quint32(aceHeader), QStringLiteral("ACE archive"), {}};
    if (data.size() >= 24 && data.startsWith("XDBF"))
        return {ModuleFormat::XDBF, 0, QStringLiteral("Xbox 360 Database (XDBF/GPD)"), {}};
    if (data.startsWith("NUP\x01"))
        return {ModuleFormat::NUP, 0, QStringLiteral("Nintendo Switch NUP container"), {}};
    if (data.size() >= 32 && data.startsWith("DXBC"))
        return {ModuleFormat::DXBC, 0, QStringLiteral("DirectX Shader Container"), {}};
    if (data.size() >= 10 && data.startsWith("XNB") &&
        (uchar(data[4]) == 4 || uchar(data[4]) == 5) &&
        (uchar(data[5]) & ~0xc1u) == 0 && (uchar(data[5]) & 0xc0u) != 0xc0u)
        return {ModuleFormat::XNB, 0, QStringLiteral("XNA / MonoGame compiled content"), {}};
    if (fs::UfsReader::detect(
            reinterpret_cast<const std::uint8_t*>(data.constData()),
            static_cast<std::size_t>(data.size())))
        return {ModuleFormat::UFS, 0, QStringLiteral("Unix File System (UFS)"), {}};
    if (data.size() >= 28) {
        const quint32 offset = nsisHeaderOffset(data);
        if (offset != std::numeric_limits<quint32>::max())
            return {ModuleFormat::NSIS, offset,
                    QStringLiteral("Nullsoft Scriptable Install System installer"), {}};
    }
    if (data.size() >= 4 && data.startsWith("ITSF"))
        return {ModuleFormat::CHM, 0, QStringLiteral("Microsoft Compiled HTML Help (CHM)"), {}};
    if (data.size() >= 4 && std::memcmp(data.constData(), "\xED\xAB\xEE\xDB", 4) == 0)
        return {ModuleFormat::RPM, 0, QStringLiteral("RPM package"), {}};
    if (data.startsWith("xar!"))
        return {ModuleFormat::XAR, 0, QStringLiteral("XAR archive"), {}};
    if (hasArjHeader(data))
        return {ModuleFormat::ARJ, 0, QStringLiteral("ARJ archive"), {}};
    const int arjOffset = findArjHeader(data, 16 * 1024 * 1024);
    if (arjOffset >= 0)
        return {ModuleFormat::ARJ, quint32(arjOffset),
                QStringLiteral("ARJ self-extracting archive"), {}};
    const QByteArray rar5Marker("Rar!\x1a\x07\x01\x00", 8);
    const qsizetype rar5Offset = data.left(qMin<qsizetype>(
        data.size(), qsizetype(1024 * 1024 + 8))).indexOf(rar5Marker);
    if (rar5Offset >= 0)
        return {ModuleFormat::RAR5, quint32(rar5Offset), QStringLiteral("RAR5 archive"), {}};
    const QByteArray rarMarker("Rar!\x1a\x07\x00", 7);
    const qsizetype rarOffset = data.left(qMin<qsizetype>(
        data.size(), qsizetype(1024 * 1024 + 7))).indexOf(rarMarker);
    if (rarOffset >= 0)
        return {ModuleFormat::RAR4, quint32(rarOffset), QStringLiteral("RAR4 archive"), {}};

    if (data.size() >= 6 && data[0] == '7' && data[1] == 'z' &&
        static_cast<unsigned char>(data[2]) == 0xBC &&
        static_cast<unsigned char>(data[3]) == 0xAF && data[4] == '\'' &&
        static_cast<unsigned char>(data[5]) == 0x1C)
        return {ModuleFormat::SEVEN_ZIP, 0, QStringLiteral("7-Zip archive"), {}};

    if (data.size() >= 4 && static_cast<unsigned char>(data[0]) == 0x77 &&
        static_cast<unsigned char>(data[1]) == 0x04 &&
        static_cast<unsigned char>(data[2]) == 0x02 &&
        static_cast<unsigned char>(data[3]) == 0xBE)
        return {ModuleFormat::WPI, 0, QStringLiteral("OS/2 WarpIN package"), {}};

    if (data.size() >= 4 && data.startsWith(QByteArrayLiteral("PACK")))
        return {ModuleFormat::QUAKE_PAK, 0, QStringLiteral("Quake PAK archive"), {}};
    if (data.size() >= 4 && data.left(4) == QByteArray::fromHex("42480507"))
        return {ModuleFormat::BLAKHOLE, 0, QStringLiteral("BlakHole archive"), {}};
    if (NarcModule::hasHeader(data))
        return {ModuleFormat::NARC, 0, QStringLiteral("Nintendo DS NARC archive"), {}};

    if (hasLzipHeader(data))
        return {ModuleFormat::LZIP, 0, QStringLiteral("Lzip compressed stream"), {}};

    if (hasZstdHeader(data))
        return {ModuleFormat::ZSTD, 0, QStringLiteral("Zstandard compressed stream"), {}};

    if (AppleForkModule::hasHeader(data))
        return {ModuleFormat::APPLE_SINGLE, 0, QStringLiteral("AppleSingle file"), {}};
    if (AppleForkModule::hasDoubleHeader(data))
        return {ModuleFormat::APPLE_DOUBLE, 0, QStringLiteral("AppleDouble header file"), {}};
    if (MacBinaryModule::hasHeader(data))
        return {ModuleFormat::MAC_BINARY, 0, QStringLiteral("MacBinary file"), {}};
    if (BinHexModule::hasHeader(data))
        return {ModuleFormat::BINHEX, 0, QStringLiteral("BinHex 4.0 file"), {}};

    if (ResourceForkModule::hasHeader(data))
        return {ModuleFormat::MAC_RESOURCE_FORK, 0, QStringLiteral("Apple resource fork"), {}};

    if (data.size() >= 3 && uchar(data.at(0)) == 0x1F &&
        uchar(data.at(1)) == 0x8B && uchar(data.at(2)) == 8)
        return {ModuleFormat::GZIP, 0, QStringLiteral("GZIP compressed stream"), {}};

    if (data.size() >= 4 && data.startsWith("BZh") && data.at(3) >= '1' && data.at(3) <= '9')
        return {ModuleFormat::BZIP2, 0, QStringLiteral("BZIP2 compressed stream"), {}};

    if (data.size() >= 6 && std::memcmp(data.constData(), "\xFD" "7zXZ\0", 6) == 0)
        return {ModuleFormat::XZ, 0, QStringLiteral("XZ compressed stream"), {}};

    if (data.size() >= 8 && data.startsWith("!<arch>\n"))
        return {ModuleFormat::AR, 0, QStringLiteral("Unix ar archive"), {}};

    if (data.size() >= 6 && (data.startsWith("070701") || data.startsWith("070702") ||
        data.startsWith("070707") || data.startsWith("070727") ||
        data.startsWith(QByteArray::fromHex("c771")) ||
        data.startsWith(QByteArray::fromHex("71c7"))))
        return {ModuleFormat::CPIO, 0, QStringLiteral("CPIO archive"), {}};

    if (data.size() >= 3 && uchar(data.at(0)) == 0x1f && uchar(data.at(1)) == 0x9d)
        return {ModuleFormat::UNIX_COMPRESS, 0, QStringLiteral("Unix compress (.Z) stream"), {}};

    if (XxencodeModule::hasHeader(data))
        return {ModuleFormat::XXE, 0, QStringLiteral("XXencoded file"), {}};

    if (UuencodeModule::hasHeader(data))
        return {ModuleFormat::UUE, 0, QStringLiteral("UUencoded file"), {}};
    if (Ascii85Module::hasHeader(data))
        return {ModuleFormat::ASCII85, 0, QStringLiteral("Adobe ASCII85 encoded data"), {}};
    if (BtoaModule::hasHeader(data))
        return {ModuleFormat::BTOA, 0, QStringLiteral("btoa encoded data"), {}};
    if (YencModule::hasHeader(data))
        return {ModuleFormat::YENC, 0, QStringLiteral("yEnc encoded data"), {}};

    if (IhexModule::hasHeader(data))
        return {ModuleFormat::INTEL_HEX, 0, QStringLiteral("Intel HEX firmware"), {}};
    if (SrecModule::hasHeader(data))
        return {ModuleFormat::MOTOROLA_SREC, 0, QStringLiteral("Motorola S-Record firmware"), {}};
    if (TiTxtModule::hasHeader(data))
        return {ModuleFormat::TI_TXT, 0, QStringLiteral("TI-TXT firmware"), {}};
    if (TekHexModule::hasHeader(data))
        return {ModuleFormat::TEKTRONIX_HEX, 0,
                QStringLiteral("Tektronix Extended HEX firmware"), {}};

    if (LhaModule::hasHeader(data))
        return {ModuleFormat::LHA, 0, QStringLiteral("LHA / LZH archive"), {}};

    if (MsgModule::hasDirectoryMarkers(data))
        return {ModuleFormat::MSG, 0, QStringLiteral("Microsoft Outlook MSG message"), {}};
    if (data.startsWith("EXPH") || data.startsWith("EXSH"))
        return {ModuleFormat::EAPPX, 0, QStringLiteral("Encrypted AppX/MSIX package"), {}};
    if (data.startsWith("EXBH"))
        return {ModuleFormat::EAPPXBUNDLE, 0, QStringLiteral("Encrypted AppX/MSIX bundle"), {}};

    if (AsarModule::isHeader(data))
        return {ModuleFormat::ASAR, 0, QStringLiteral("Electron ASAR archive"), {}};

    if (hasPs3PupMagic(data))
        return {ModuleFormat::PS3_PUP, 0,
                QStringLiteral("PlayStation 3 Update Package (PUP)"), {}};
    const qint64 ps2RomdirOffset = findPs2Romdir(data);
    if (ps2RomdirOffset >= 0)
        return {ModuleFormat::PS2_ROMDIR, quint32(ps2RomdirOffset),
                QStringLiteral("PlayStation 2 ROMDIR / IOPRP image"), {}};
    if (isPlayReadyXapHeader(data))
        return {ModuleFormat::XAP, 0,
                QStringLiteral("Windows Phone XAP (PlayReady encrypted)"), {}};
    if (isOs2EaList(data))
        return {ModuleFormat::OS2_EA, 0, QStringLiteral("OS/2 extended attribute list (FEALIST)"), {}};
    const ModuleFormatInfo direct = directOs2Executable(data);
    if (direct.format != ModuleFormat::Unknown) return direct;
    // This function deliberately recognises only formats with deterministic
    // signatures in the supplied prefix. It is invoked for arbitrary PE/NE/LX
    // resources, so loose structural guesses would create false expand arrows.
    if (data.size() >= 16 && std::memcmp(data.constData() + 4, "SignedImage ", 12) == 0)
        return {ModuleFormat::FFU, 0, QStringLiteral("Microsoft Full Flash Update (FFU)"), {}};
    if (data.size() >= 31 && std::memcmp(data.constData(), "FSF\0", 4) == 0 &&
        readBe16(data, 20) == 1 && readBe16(data, 22) >= 15 &&
        readBe16(data, 24) == 1 && quint8(data.at(30)) > 0)
        return {ModuleFormat::SIEMENS_FSF, 0,
                QStringLiteral("Siemens FSF Windows CE flash-file archive"), {}};
    if (isSiemensFwfHeader(data))
        return {ModuleFormat::SIEMENS_FWF, 0,
                QStringLiteral("Siemens FWF OMS firmware archive"), {}};
    if (isSiemensAdonisFlatHeader(data))
        return {ModuleFormat::SIEMENS_ADONIS, 0,
                QStringLiteral("Siemens ADONIS / SMART_OS flat ARM image"), {}};
    if (DotNetResourcesModule::hasCandidateHeader(data))
        return {ModuleFormat::DOTNET_RESOURCES, 0, QStringLiteral(".NET binary resources"), {}};
    if (isResxDocument(data))
        return {ModuleFormat::RESX, 0, QStringLiteral(".NET XML resource (RESX)"), {}};
    if (isB000ffHeader(data) ||
        (data.size() >= 6 && std::memcmp(data.constData(), "NOSAJ\0", 6) == 0) ||
        (data.size() >= 16 && std::memcmp(data.constData(), "ARNOLDBOOTBLOCK\0", 16) == 0) ||
        (data.size() >= 5 && std::memcmp(data.constData(), "iPAQ ", 5) == 0) ||
        hasWmstoreTable(data) || hasSymbolFlashTable(data))
        return {ModuleFormat::WINCE_ROM, 0, QStringLiteral("Windows CE ROM / IMGFS"), {}};
    if (isZipHeader(data))
        return {ModuleFormat::ZIP, 0, QStringLiteral("ZIP archive"), {}};
    if (isTarHeader(data))
        return {ModuleFormat::TAR, 0, QStringLiteral("TAR archive"), {}};
    if (data.size() >= 4 && std::memcmp(data.constData(), "MSCF", 4) == 0)
        return {ModuleFormat::CAB, 0, QStringLiteral("Microsoft Cabinet (CAB) archive"), {}};
    if (data.size() >= 8 && data.left(8) == QByteArray("SZDD\x88\xF0\x27\x33", 8))
        return {ModuleFormat::SZDD, 0, QStringLiteral("Microsoft Compress SZDD archive"), {}};
    if (data.size() >= 8 && data.left(8) == QByteArray("KWAJ\x88\xF0\x27\xD1", 8))
        return {ModuleFormat::KWAJ, 0, QStringLiteral("Microsoft KWAJ compressed file"), {}};
    if (data.size() >= 8 && data.left(8) == QByteArray("AFCWGPSM", 8))
        return {ModuleFormat::XBCOMPRESS, 0, QStringLiteral("Microsoft XBCOMPRESS file"), {}};
    if (data.size() >= 8 && std::memcmp(data.constData(), "MSWIM\0\0\0", 8) == 0)
        return {ModuleFormat::WIM, 0, QStringLiteral("Windows Imaging (WIM) image"), {}};
    if (hasTibLegacyHeader(data)) return {ModuleFormat::TIB, 0, QStringLiteral("Acronis TIB backup"), {}};
    if (hasTibxHeader(data)) return {ModuleFormat::TIBX, 0, QStringLiteral("Acronis TIBX backup"), {}};
    if (data.size() >= 4 && std::memcmp(data.constData(), "KDMV", 4) == 0)
        return {ModuleFormat::VMDK, 0, QStringLiteral("VMware Virtual Disk (VMDK)"), {}};
    if (data.size() >= 4 && std::memcmp(data.constData(), "QED\0", 4) == 0)
        return {ModuleFormat::QED, 0, QStringLiteral("QEMU Enhanced Disk (QED)"), {}};
    if (data.size() >= 8 && (data.startsWith("OOOM") || data.startsWith("MOOO")) &&
        (readBe32(data, 4) == 1 || readBe32(data, 4) == 2 || readBe32(data, 4) == 3 ||
         (data.startsWith("MOOO") && readLe32(data, 4) == 1)))
        return {ModuleFormat::COW, 0, QStringLiteral("Legacy QEMU / UML COW disk"), {}};
    if ((data.size() >= 256 && readLe32(data, 0) == 0x02468ACEU &&
         (readLe32(data, 4) == 1 || readLe32(data, 4) == 2)) ||
        (data.size() >= 40 && data.startsWith("Bochs Virtual HD Image") && data[22] == 0 &&
         data.mid(32, 8) == QByteArray("Redolog\0", 8)))
        return {ModuleFormat::BOCHS, 0, QStringLiteral("Bochs disk image"), {}};
    if (data.size() >= 8 &&
        static_cast<unsigned char>(data[0]) == 0x51 &&
        static_cast<unsigned char>(data[1]) == 0x46 &&
        static_cast<unsigned char>(data[2]) == 0x49 &&
        static_cast<unsigned char>(data[3]) == 0xFB) {
        const quint32 version =
            (quint32(static_cast<unsigned char>(data[4])) << 24) |
            (quint32(static_cast<unsigned char>(data[5])) << 16) |
            (quint32(static_cast<unsigned char>(data[6])) << 8) |
            quint32(static_cast<unsigned char>(data[7]));
        if (version >= 1 && version <= 3)
            return {version == 1 ? ModuleFormat::QCOW : ModuleFormat::QCOW2, 0,
                    version == 1 ? QStringLiteral("QEMU Copy-On-Write image (QCOW)")
                                 : QStringLiteral("QEMU Copy-On-Write image (QCOW2)"), {}};
    }
    if (data.size() >= 8 && std::memcmp(data.constData(), "vhdxfile", 8) == 0)
        return {ModuleFormat::VHDX, 0, QStringLiteral("Microsoft Virtual Hard Disk v2 (VHDX)"), {}};
    if (data.size() >= 8 && std::memcmp(data.constData(), "$SDI0001", 8) == 0)
        return {ModuleFormat::SDI, 0, QStringLiteral("System Deployment Image (SDI)"), {}};
    if (data.size() >= 4) {
        const QByteArray magic = data.left(4);
        if (magic == QByteArrayLiteral("XBEH"))
            return {ModuleFormat::XBE, 0, QStringLiteral("Original Xbox Executable (XBE)"), {}};
        if (magic == QByteArrayLiteral("XEX1") || magic == QByteArrayLiteral("XEX2"))
            return {ModuleFormat::XEX, 0, QStringLiteral("Xbox 360 Executable (XEX)"), {}};
        if (magic == QByteArrayLiteral("XUIZ"))
            return {ModuleFormat::XUIZ, 0, QStringLiteral("Xbox 360 XUIZ archive"), {}};
        if (magic == QByteArrayLiteral("LIVE") || magic == QByteArrayLiteral("PIRS"))
            return {ModuleFormat::LIVE_PIRS, 0, QStringLiteral("Xbox 360 STFS LIVE/PIRS container"), {}};
        if (magic == QByteArrayLiteral("CON "))
            return {ModuleFormat::CON, 0, QStringLiteral("Xbox 360 STFS CON container"), {}};
    }
    if (readLe16(data, 0) == 0x5A4D && data.size() >= 0x40) {
        const quint32 nh = readLe32(data, 0x3c);
        if (nh + 2 <= quint32(data.size())) {
            const quint16 sig = readLe16(data, nh);
            if (sig == 0x454E) return {ModuleFormat::NE, nh, QStringLiteral("New Executable (NE)"), {}};
            if (sig == 0x454C) return {ModuleFormat::LE, nh, QStringLiteral("Linear Executable (LE)"), {}};
            if (sig == 0x584C) return {ModuleFormat::LX, nh, QStringLiteral("Linear Executable (LX)"), {}};
            if (nh + 4 <= quint32(data.size()) && readLe32(data, nh) == 0x00004550)
                return {ModuleFormat::PE, nh, QStringLiteral("Portable Executable (PE)"), {}};
        }
        return {ModuleFormat::DosMZ, nh, QStringLiteral("DOS MZ executable"), {}};
    }
    return {};
}


ModuleFormat ModuleFormatDetector::zipPackageFormatForName(const QString& fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == QStringLiteral("appx")) return ModuleFormat::APPX;
    if (suffix == QStringLiteral("msix")) return ModuleFormat::MSIX;
    if (suffix == QStringLiteral("appxbundle")) return ModuleFormat::APPXBUNDLE;
    if (suffix == QStringLiteral("xap")) return ModuleFormat::XAP;
    if (suffix == QStringLiteral("apk")) return ModuleFormat::ANDROID_APK;
    return ModuleFormat::Unknown;
}

QString ModuleFormatDetector::formatName(ModuleFormat format)
{
    switch (format) {
    case ModuleFormat::ACE: return QStringLiteral("ACE");
    case ModuleFormat::ALZ: return QStringLiteral("ALZ");
    case ModuleFormat::EGG: return QStringLiteral("EGG");
    case ModuleFormat::ISZ: return QStringLiteral("ISZ");
    case ModuleFormat::DosMZ: return QStringLiteral("MZ");
    case ModuleFormat::PE: return QStringLiteral("PE");
    case ModuleFormat::NE: return QStringLiteral("NE");
    case ModuleFormat::LE: return QStringLiteral("LE");
    case ModuleFormat::LX: return QStringLiteral("LX");
    case ModuleFormat::XEX: return QStringLiteral("XEX");
    case ModuleFormat::XBE: return QStringLiteral("XBE");
    case ModuleFormat::XUIZ: return QStringLiteral("XUIZ");
    case ModuleFormat::LIVE_PIRS: return QStringLiteral("LIVE/PIRS");
    case ModuleFormat::CON: return QStringLiteral("CON");
    case ModuleFormat::OS2_PACK: return QStringLiteral("OS/2 PACK");
    case ModuleFormat::SZDD: return QStringLiteral("SZDD");
    case ModuleFormat::KWAJ: return QStringLiteral("KWAJ");
    case ModuleFormat::XBCOMPRESS: return QStringLiteral("XBCOMPRESS");
    case ModuleFormat::NSIS: return QStringLiteral("NSIS");
    case ModuleFormat::ANDROID_SPARSE: return QStringLiteral("Android sparse");
    case ModuleFormat::ANDROID_SUPER: return QStringLiteral("Android super");
    case ModuleFormat::XNB: return QStringLiteral("XNA / MonoGame XNB");
    case ModuleFormat::DXBC: return QStringLiteral("DirectX Shader Container");
    case ModuleFormat::NUP: return QStringLiteral("Nintendo Switch NUP");
    case ModuleFormat::XDBF: return QStringLiteral("Xbox 360 Database (XDBF/GPD)");
    case ModuleFormat::ANDROID_APK: return QStringLiteral("Android APK");
    case ModuleFormat::GZIP: return QStringLiteral("GZIP");
    case ModuleFormat::XZ: return QStringLiteral("XZ");
    case ModuleFormat::BZIP2: return QStringLiteral("BZIP2");
    case ModuleFormat::AR: return QStringLiteral("AR");
    case ModuleFormat::CPIO: return QStringLiteral("CPIO");
    case ModuleFormat::UNIX_COMPRESS: return QStringLiteral("UNIX_COMPRESS");
    case ModuleFormat::UUE: return QStringLiteral("UUE");
    case ModuleFormat::INTEL_HEX: return QStringLiteral("IHEX");
    case ModuleFormat::DEB: return QStringLiteral("DEB");
    case ModuleFormat::RPM: return QStringLiteral("RPM");
    case ModuleFormat::CHM: return QStringLiteral("CHM");
    case ModuleFormat::LHA: return QStringLiteral("LHA");
    case ModuleFormat::PMA: return QStringLiteral("PMA");
    case ModuleFormat::PEA: return QStringLiteral("PEA");
    case ModuleFormat::BLAKHOLE: return QStringLiteral("BlakHole");
    case ModuleFormat::UPX: return QStringLiteral("UPX");
    case ModuleFormat::SBL1: return QStringLiteral("Qualcomm SBL1");
    case ModuleFormat::ELF_FIRMWARE: return QStringLiteral("ELF firmware");
    case ModuleFormat::UEFI_FIRMWARE_VOLUME: return QStringLiteral("UEFI firmware volume");
    case ModuleFormat::SIMS3PACK: return QStringLiteral("The Sims 3 package");
    case ModuleFormat::SYMBIAN_SIS: return QStringLiteral("Symbian SIS/SISX");
    case ModuleFormat::VEEAM_VBK: return QStringLiteral("Veeam VBK");
    case ModuleFormat::LITTLEFS: return QStringLiteral("LittleFS");
    case ModuleFormat::SPIFFS: return QStringLiteral("SPIFFS");
    case ModuleFormat::JFFS2: return QStringLiteral("JFFS2");
    case ModuleFormat::Erofs: return QStringLiteral("EROFS");
    case ModuleFormat::F2FS: return QStringLiteral("F2FS");
    case ModuleFormat::DC42: return QStringLiteral("DC42");
    case ModuleFormat::DART: return QStringLiteral("DART");
    case ModuleFormat::TWOIMG: return QStringLiteral("2IMG");
    case ModuleFormat::MINIX: return QStringLiteral("MINIX");
    case ModuleFormat::ROMFS: return QStringLiteral("ROMFS");
    case ModuleFormat::SYSV_BFS: return QStringLiteral("System V BFS");
    case ModuleFormat::BEFS: return QStringLiteral("BeFS");
    case ModuleFormat::REFS: return QStringLiteral("ReFS");
    case ModuleFormat::QNX4: return QStringLiteral("QNX 4");
    case ModuleFormat::QNX6: return QStringLiteral("QNX 6");
    case ModuleFormat::BTOA: return QStringLiteral("btoa");
    case ModuleFormat::Z85: return QStringLiteral("Z85");
    case ModuleFormat::PRODOS: return QStringLiteral("ProDOS");
    case ModuleFormat::PASCAL: return QStringLiteral("Apple Pascal");
    case ModuleFormat::CPM: return QStringLiteral("CP/M");
    case ModuleFormat::HFS: return QStringLiteral("HFS");
    case ModuleFormat::MFS: return QStringLiteral("MFS");
    case ModuleFormat::AMIGA_VOLUME: return QStringLiteral("Amiga DOS volume");
    case ModuleFormat::APPLE_DOS: return QStringLiteral("Apple DOS");
    case ModuleFormat::ACORN_DFS: return QStringLiteral("Acorn DFS");
    case ModuleFormat::WATFORD_DFS: return QStringLiteral("Watford DFS");
    case ModuleFormat::ADFS: return QStringLiteral("Acorn ADFS");
    case ModuleFormat::JFFS: return QStringLiteral("JFFS");
    case ModuleFormat::SEVEN_ZIP: return QStringLiteral("7-Zip");
    case ModuleFormat::RAR4: return QStringLiteral("RAR4");
    case ModuleFormat::RAR5: return QStringLiteral("RAR5");
    case ModuleFormat::LZIP: return QStringLiteral("LZIP");
    case ModuleFormat::ZSTD: return QStringLiteral("ZSTD");
    case ModuleFormat::BROTLI: return QStringLiteral("Brotli");
    case ModuleFormat::LZ4: return QStringLiteral("LZ4");
    case ModuleFormat::XXE: return QStringLiteral("XXE");
    case ModuleFormat::YENC: return QStringLiteral("yEnc");
    case ModuleFormat::MOTOROLA_SREC: return QStringLiteral("SREC");
    case ModuleFormat::TI_TXT: return QStringLiteral("TI_TXT");
    case ModuleFormat::TEKTRONIX_HEX: return QStringLiteral("TEKTRONIX_HEX");
    case ModuleFormat::ASCII85: return QStringLiteral("ASCII85");
    case ModuleFormat::ASCIIHEX: return QStringLiteral("ASCIIHEX");
    case ModuleFormat::BASE64: return QStringLiteral("BASE64");
    case ModuleFormat::BASE32: return QStringLiteral("BASE32");
    case ModuleFormat::BASE16: return QStringLiteral("BASE16");
    case ModuleFormat::QUOTED_PRINTABLE: return QStringLiteral("QUOTED_PRINTABLE");
    case ModuleFormat::ZPAQ: return QStringLiteral("ZPAQ");
    case ModuleFormat::ARJ: return QStringLiteral("ARJ");
    case ModuleFormat::XAR: return QStringLiteral("XAR");
    case ModuleFormat::LZMA: return QStringLiteral("LZMA");
    case ModuleFormat::SIEMENS_IMG: return QStringLiteral("Siemens IMG");
    case ModuleFormat::SIEMENS_ADONIS: return QStringLiteral("Siemens ADONIS");
    case ModuleFormat::SIEMENS_FWF: return QStringLiteral("Siemens FWF");
    case ModuleFormat::SIEMENS_FSF: return QStringLiteral("Siemens FSF");
    case ModuleFormat::ISO9660: return QStringLiteral("ISO 9660");
    case ModuleFormat::DAA: return QStringLiteral("DAA");
    case ModuleFormat::WIM: return QStringLiteral("WIM");
    case ModuleFormat::TIBX: return QStringLiteral("TIBX");
    case ModuleFormat::TIB: return QStringLiteral("TIB");
    case ModuleFormat::UNREAL_PAK: return QStringLiteral("Unreal PAK");
    case ModuleFormat::FAT: return QStringLiteral("FAT");
    case ModuleFormat::UDF: return QStringLiteral("UDF");
    case ModuleFormat::UFS: return QStringLiteral("UFS");
    case ModuleFormat::EXFAT: return QStringLiteral("exFAT");
    case ModuleFormat::VMDK: return QStringLiteral("VMDK");
    case ModuleFormat::VHD: return QStringLiteral("VHD");
    case ModuleFormat::VDI: return QStringLiteral("VDI");
    case ModuleFormat::QCOW: return QStringLiteral("QCOW");
    case ModuleFormat::QCOW2: return QStringLiteral("QCOW2");
    case ModuleFormat::QED: return QStringLiteral("QED");
    case ModuleFormat::COW: return QStringLiteral("COW");
    case ModuleFormat::CSO: return QStringLiteral("CSO");
    case ModuleFormat::ZSO: return QStringLiteral("ZSO");
    case ModuleFormat::DAX: return QStringLiteral("DAX");
    case ModuleFormat::NRG: return QStringLiteral("NRG");
    case ModuleFormat::AMIGA_DMS: return QStringLiteral("Amiga DMS");
    case ModuleFormat::BOCHS: return QStringLiteral("BOCHS");
    case ModuleFormat::CLOOP: return QStringLiteral("CLOOP");
    case ModuleFormat::SPARSEBUNDLE: return QStringLiteral("Sparsebundle");
    case ModuleFormat::SPARSEIMAGE: return QStringLiteral("Sparseimage");
    case ModuleFormat::HDX: return QStringLiteral("HDX");
    case ModuleFormat::NHD: return QStringLiteral("NHD");
    case ModuleFormat::VHDX: return QStringLiteral("VHDX");
    case ModuleFormat::SDI: return QStringLiteral("SDI");
    case ModuleFormat::XVA: return QStringLiteral("XVA");
    case ModuleFormat::SWAP: return QStringLiteral("Swap");
    case ModuleFormat::LVM: return QStringLiteral("LVM");
    case ModuleFormat::EXT: return QStringLiteral("ext");
    case ModuleFormat::NTFS: return QStringLiteral("NTFS");
    case ModuleFormat::XFS: return QStringLiteral("XFS");
    case ModuleFormat::JFS: return QStringLiteral("JFS");
    case ModuleFormat::JFS2: return QStringLiteral("AIX JFS2");
    case ModuleFormat::HPFS: return QStringLiteral("HPFS");
    case ModuleFormat::SQUASHFS: return QStringLiteral("SquashFS");
    case ModuleFormat::CRAMFS: return QStringLiteral("CramFS");
    case ModuleFormat::HFSPLUS: return QStringLiteral("HFS+");
    case ModuleFormat::DMG: return QStringLiteral("DMG");
    case ModuleFormat::BTRFS: return QStringLiteral("Btrfs");
    case ModuleFormat::REGISTRY: return QStringLiteral("Registry");
    case ModuleFormat::BOOTCONFIG: return QStringLiteral("BCD");
    case ModuleFormat::CAB: return QStringLiteral("CAB");
    case ModuleFormat::RAW_DISK: return QStringLiteral("RAW");
    case ModuleFormat::ZIP: return QStringLiteral("ZIP");
    case ModuleFormat::TAR: return QStringLiteral("TAR");
    case ModuleFormat::ASAR: return QStringLiteral("ASAR");
    case ModuleFormat::LINUX_RAID: return QStringLiteral("Linux RAID");
    case ModuleFormat::DYNAMIC_DISK: return QStringLiteral("Dynamic Disk");
    case ModuleFormat::WINCE_ROM: return QStringLiteral("Windows CE ROM / IMGFS");
    case ModuleFormat::FFU: return QStringLiteral("FFU");
    case ModuleFormat::OS2_EA: return QStringLiteral("OS/2 EA");
    case ModuleFormat::RESX: return QStringLiteral("RESX");
    case ModuleFormat::DOTNET_RESOURCES: return QStringLiteral(".resources");
    case ModuleFormat::CUE_BIN: return QStringLiteral("BIN/CUE");
    case ModuleFormat::FLOPPY_IMAGE: return QStringLiteral("Floppy image");
    case ModuleFormat::PS3_PUP: return QStringLiteral("PS3 PUP");
    case ModuleFormat::APPX: return QStringLiteral("APPX");
    case ModuleFormat::MSIX: return QStringLiteral("MSIX");
    case ModuleFormat::APPXBUNDLE: return QStringLiteral("APPXBUNDLE");
    case ModuleFormat::EAPPX: return QStringLiteral("EAPPX");
    case ModuleFormat::EMSIX: return QStringLiteral("EMSIX");
    case ModuleFormat::EAPPXBUNDLE: return QStringLiteral("EAPPXBUNDLE");
    case ModuleFormat::EMSIXBUNDLE: return QStringLiteral("EMSIXBUNDLE");
    case ModuleFormat::XAP: return QStringLiteral("XAP");
    case ModuleFormat::WAD: return QStringLiteral("WAD");
    case ModuleFormat::MTF: return QStringLiteral("MTF / BKF");
    case ModuleFormat::MDF_MDS: return QStringLiteral("MDF / MDS");
    case ModuleFormat::PARALLELS_HDD: return QStringLiteral("Parallels HDD");
    case ModuleFormat::PS2_ROMDIR: return QStringLiteral("PS2 ROMDIR");
    case ModuleFormat::MSI: return QStringLiteral("MSI");
    case ModuleFormat::MSG: return QStringLiteral("MSG");
    case ModuleFormat::MAC_RESOURCE_FORK: return QStringLiteral("RESOURCE_FORK");
    case ModuleFormat::APPLE_SINGLE: return QStringLiteral("AppleSingle");
    case ModuleFormat::APPLE_DOUBLE: return QStringLiteral("AppleDouble");
    case ModuleFormat::MAC_BINARY: return QStringLiteral("MacBinary");
    case ModuleFormat::BINHEX: return QStringLiteral("BinHex 4.0");
    case ModuleFormat::QUAKE_PAK: return QStringLiteral("Quake PAK");
    case ModuleFormat::NARC: return QStringLiteral("NARC");
    case ModuleFormat::TIA_PROJECT: return QStringLiteral("TIA Portal project");
    case ModuleFormat::WINCC_PROJECT: return QStringLiteral("WinCC Classic project");
    case ModuleFormat::WPI: return QStringLiteral("OS/2 WarpIN");
    case ModuleFormat::Unknown: return QStringLiteral("Unknown");
    }
    return QStringLiteral("Unknown");
}

} // namespace peare

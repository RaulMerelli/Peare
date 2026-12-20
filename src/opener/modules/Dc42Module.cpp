#include "Dc42Module.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"

#include <QTextCodec>

namespace peare {
namespace {

const int kHeaderSize = 84;

quint32 be32(const QByteArray& bytes, int pos)
{
    return (quint32(uchar(bytes[pos])) << 24) | (quint32(uchar(bytes[pos + 1])) << 16) |
           (quint32(uchar(bytes[pos + 2])) << 8) | quint32(uchar(bytes[pos + 3]));
}

struct Header {
    quint32 dataSize;
    quint32 tagSize;
    quint32 dataChecksum;
    quint32 tagChecksum;
    int nameLength;
};

bool parseHeader(const QByteArray& bytes, Header* header)
{
    if (!header || bytes.size() < kHeaderSize || uchar(bytes[0]) > 63 ||
        uchar(bytes[80]) > 3 || uchar(bytes[82]) != 1 || uchar(bytes[83]) != 0)
        return false;
    header->nameLength = uchar(bytes[0]);
    header->dataSize = be32(bytes, 64);
    header->tagSize = be32(bytes, 68);
    header->dataChecksum = be32(bytes, 72);
    header->tagChecksum = be32(bytes, 76);
    return header->dataSize != 0 && header->dataSize % 512 == 0 && header->tagSize % 12 == 0;
}

bool readHeader(const fs::ByteStorePtr& image, QByteArray* bytes, Header* header)
{
    if (!image || image->capacity() < kHeaderSize) return false;
    bytes->resize(kHeaderSize);
    if (!image->readExactlyChecked(0, reinterpret_cast<std::uint8_t*>(bytes->data()), kHeaderSize) ||
        !parseHeader(*bytes, header)) return false;
    const quint64 end = quint64(kHeaderSize) + header->dataSize + header->tagSize;
    return end <= quint64(image->capacity());
}

bool checksum(const fs::IByteStore& image, qint64 offset, quint32 length, quint32* result)
{
    quint32 sum = 0;
    std::uint8_t buffer[65536];
    while (length != 0) {
        const int count = int(std::min<quint32>(length, sizeof(buffer)));
        if (!image.readExactlyChecked(offset, buffer, count)) return false;
        for (int i = 0; i < count; i += 2) {
            sum += (quint32(buffer[i]) << 8) | quint32(buffer[i + 1]);
            sum = (sum >> 1) | (sum << 31);
        }
        offset += count;
        length -= quint32(count);
    }
    *result = sum;
    return true;
}

}  // namespace

bool Dc42Module::hasPrefix(const QByteArray& data)
{
    Header header;
    if (!parseHeader(data, &header)) return false;
    // The header has no unique magic; use standard sizes for cheap nested probes.
    const quint32 sizes[] = {400 * 1024, 800 * 1024, 720 * 1024, 1440 * 1024};
    return header.dataSize == sizes[uchar(data[80])];
}

bool Dc42Module::hasHeader(const fs::ByteStorePtr& image)
{
    QByteArray bytes;
    Header header;
    return readHeader(image, &bytes, &header);
}

ModulePtr Dc42Module::open(const fs::ByteStorePtr& image, const QString& name)
{
    auto module = peare::makeUnique<Dc42Module>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::DC42;
    module->info_.description = QStringLiteral("Apple Disk Copy 4.2");
    QByteArray bytes;
    Header header;
    if (!readHeader(image, &bytes, &header)) {
        module->info_.error = QStringLiteral("Invalid or truncated Disk Copy image");
        return ModulePtr(std::move(module));
    }
    quint32 dataSum = 0, tagSum = 0;
    const qint64 tagOffset = qint64(kHeaderSize) + header.dataSize;
    // The first tag is excluded for compatibility with early Disk Copy versions.
    if (!checksum(*image, kHeaderSize, header.dataSize, &dataSum) ||
        (header.tagSize > 12 && !checksum(*image, tagOffset + 12, header.tagSize - 12, &tagSum))) {
        module->info_.error = QStringLiteral("Cannot read Disk Copy image");
        return ModulePtr(std::move(module));
    }
    if (dataSum != header.dataChecksum || tagSum != header.tagChecksum) {
        module->info_.error = QStringLiteral("Disk Copy checksum mismatch");
        return ModulePtr(std::move(module));
    }
    QTextCodec* codec = QTextCodec::codecForName("macintosh");
    if (header.nameLength && codec)
        module->info_.description += QStringLiteral(" - ") + codec->toUnicode(bytes.constData() + 1, header.nameLength);

    ResourceEntry disk;
    disk.type = QStringLiteral("DISK_DATA");
    disk.name = QStringLiteral("Disk data");
    disk.dataOffset = kHeaderSize;
    disk.dataSize = header.dataSize;
    disk.isEmbeddedFile = true;
    disk.content = std::make_shared<fs::SubStore>(image, kHeaderSize, header.dataSize);
    module->resources_.append(disk);
    if (header.tagSize) {
        ResourceEntry tags;
        tags.type = QStringLiteral("DC42_TAGS");
        tags.name = QStringLiteral("Sector tags");
        tags.dataOffset = tagOffset;
        tags.dataSize = header.tagSize;
        tags.content = std::make_shared<fs::SubStore>(image, tagOffset, header.tagSize);
        module->resources_.append(tags);
    }
    return ModulePtr(std::move(module));
}

ModulePtr Dc42Module::open(const QString& path)
{
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

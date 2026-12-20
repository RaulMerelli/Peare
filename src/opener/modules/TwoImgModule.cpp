#include "TwoImgModule.h"
#include "Compat.h"
#include "../fs/AppleNibble.h"
#include "../fs/QFileByteStore.h"

namespace peare {
namespace {

unsigned le16(const std::uint8_t* p) {
    return unsigned(p[0]) | (unsigned(p[1]) << 8);
}

quint32 le32(const std::uint8_t* p) {
    return quint32(le16(p)) | (quint32(le16(p + 2)) << 16);
}

struct Header {
    quint32 format, offset, length, commentOffset, commentLength, creatorOffset, creatorLength;
};

bool parseHeader(const std::uint8_t* p, std::size_t size, Header* h) {
    if (!p || size < 48 || p[0] != '2' || p[1] != 'I' || p[2] != 'M' || p[3] != 'G')
        return false;
    const unsigned headerSize = le16(p + 8);
    if ((headerSize != 52 && headerSize < 64) || le16(p + 10) != 1) return false;
    h->format = le32(p + 12);
    h->offset = le32(p + 24);
    h->length = le32(p + 28);
    h->commentOffset = le32(p + 32);
    h->commentLength = le32(p + 36);
    h->creatorOffset = le32(p + 40);
    h->creatorLength = le32(p + 44);
    const quint32 blocks = le32(p + 20);
    if (!h->length && h->format == 1 && p[4] == 'W' && p[5] == 'O' && p[6] == 'O' &&
        p[7] == 'F' && blocks <= 0xffffffffU / 512) h->length = blocks * 512;
    if (h->offset < headerSize || !h->length) return false;
    if (h->format == 0) return h->length % 4096 == 0;
    if (h->format == 1) return h->length % 512 == 0 && quint64(blocks) * 512 == h->length;
    return h->format == 2 && h->length == 35 * 6656;
}

bool validRange(quint32 offset, quint32 length, quint64 minimum, quint64 capacity) {
    if (!length) return true;
    return offset >= minimum && quint64(offset) + length <= capacity;
}

void addResource(QVector<ResourceEntry>& resources, const fs::ByteStorePtr& image,
                 const QString& name, const QString& type, quint32 offset, quint32 length,
                 bool embedded) {
    ResourceEntry entry;
    entry.name = name;
    entry.type = type;
    entry.dataOffset = offset;
    entry.dataSize = length;
    entry.isEmbeddedFile = embedded;
    entry.content = std::make_shared<fs::SubStore>(image, offset, length);
    resources.append(entry);
}

}  // namespace

bool TwoImgModule::hasPrefix(const QByteArray& data) {
    Header header;
    return parseHeader(reinterpret_cast<const std::uint8_t*>(data.constData()),
                       std::size_t(data.size()), &header);
}

ModulePtr TwoImgModule::open(const fs::ByteStorePtr& image, const QString& name) {
    auto module = peare::makeUnique<TwoImgModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::TWOIMG;
    module->info_.description = QStringLiteral("Apple II 2IMG disk image");
    std::uint8_t bytes[48];
    Header header;
    if (!image || !image->readExactlyChecked(0, bytes, sizeof(bytes)) ||
        !parseHeader(bytes, sizeof(bytes), &header)) {
        module->info_.error = QStringLiteral("Invalid 2IMG header");
        return ModulePtr(std::move(module));
    }
    const quint64 capacity = quint64(image->capacity());
    const quint64 dataEnd = quint64(header.offset) + header.length;
    if (dataEnd > capacity ||
        !validRange(header.commentOffset, header.commentLength, dataEnd, capacity) ||
        !validRange(header.creatorOffset, header.creatorLength,
                    header.commentLength ? quint64(header.commentOffset) + header.commentLength : dataEnd,
                    capacity)) {
        module->info_.error = QStringLiteral("Truncated or overlapping 2IMG sections");
        return ModulePtr(std::move(module));
    }
    if (header.format == 2) {
        addResource(module->resources_, image, QStringLiteral("Nibble data"),
                    QStringLiteral("APPLE_NIBBLES"), header.offset, header.length, false);
        auto raw = std::make_shared<fs::SubStore>(image, header.offset, header.length);
        fs::ByteStorePtr sectors = fs::decodeAppleNibble(raw);
        if (sectors) {
            ResourceEntry entry;
            entry.name = QStringLiteral("Disk data");
            entry.type = QStringLiteral("DISK_DATA");
            entry.dataSize = sectors->capacity();
            entry.isEmbeddedFile = true;
            entry.content = sectors;
            module->resources_.append(entry);
        } else {
            module->info_.description += QStringLiteral(" (nonstandard or damaged nibble sectors)");
        }
    } else {
        addResource(module->resources_, image, QStringLiteral("Disk data"),
                    QStringLiteral("DISK_DATA"), header.offset, header.length, true);
    }
    if (header.commentLength)
        addResource(module->resources_, image, QStringLiteral("Comment"), QStringLiteral("TEXT"),
                    header.commentOffset, header.commentLength, false);
    if (header.creatorLength)
        addResource(module->resources_, image, QStringLiteral("Creator data"),
                    QStringLiteral("APPLE_CREATOR_DATA"), header.creatorOffset, header.creatorLength, false);
    return ModulePtr(std::move(module));
}

ModulePtr TwoImgModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

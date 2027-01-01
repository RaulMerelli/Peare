#include "DmgModule.h"

#include "Compat.h"

#include "../compression/Crc32.h"
#include "../fs/DmgDisk.h"

#include <QByteArray>
#include <QFile>
#include <QStringList>
#include <QXmlStreamReader>

#include <algorithm>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace peare {
namespace {

struct BlkxBlock {
    std::int64_t firstSector = 0;
    std::int64_t sectorCount = 0;
    std::int64_t dataStart = 0;
    std::uint32_t checksumType = 0;
    std::uint32_t checksumBits = 0;
    std::uint32_t checksum = 0;
    std::vector<fs::DmgRun> runs;
};

bool runHasPayload(std::uint32_t type) {
    return type == 0x00000001U || type == 0x80000004U || type == 0x80000005U ||
           type == 0x80000006U || type == 0x80000007U || type == 0x80000008U;
}

std::uint32_t be32(const std::vector<std::uint8_t>& b, std::size_t o) {
    if (o + 4 > b.size()) return 0;
    return (std::uint32_t(b[o]) << 24) | (std::uint32_t(b[o + 1]) << 16) |
           (std::uint32_t(b[o + 2]) << 8) | std::uint32_t(b[o + 3]);
}

std::uint64_t be64(const std::vector<std::uint8_t>& b, std::size_t o) {
    return (std::uint64_t(be32(b, o)) << 32) | be32(b, o + 4);
}

std::int64_t sbe64(const std::vector<std::uint8_t>& b, std::size_t o) {
    return static_cast<std::int64_t>(be64(b, o));
}

bool verifyCrc32Range(const fs::ByteStorePtr& file, std::uint64_t offset,
                      std::uint64_t length, std::uint32_t expected) {
    const auto& table = compression::crc32Table();
    std::uint32_t crc = 0xffffffffU;
    const std::uint64_t chunkSize = 1024U * 1024U;
    while (length) {
        const std::int64_t amount = static_cast<std::int64_t>(
            std::min(length, chunkSize));
        const std::vector<std::uint8_t> bytes =
            file->readRange(static_cast<std::int64_t>(offset), amount);
        if (bytes.size() != static_cast<std::size_t>(amount)) return false;
        for (std::uint8_t byte : bytes)
            crc = (crc >> 8) ^ table[0][(crc ^ byte) & 0xffU];
        offset += static_cast<std::uint64_t>(amount);
        length -= static_cast<std::uint64_t>(amount);
    }
    return ~crc == expected;
}

bool checksumIsSupported(const std::vector<std::uint8_t>& bytes,
                         std::size_t typeOffset, std::size_t sizeOffset) {
    const std::uint32_t type = be32(bytes, typeOffset);
    const std::uint32_t bits = be32(bytes, sizeOffset);
    return (type == 0 && bits == 0) || (type == 2 && bits == 32);
}

fs::ByteStorePtr storeForFile(const QString& path) {
    auto holder = std::make_shared<QFile>(path);
    if (!holder->open(QIODevice::ReadOnly)) return nullptr;
    const qint64 size = holder->size();
    uchar* mapped = size > 0 ? holder->map(0, size) : nullptr;
    if (mapped)
        return std::make_shared<fs::ExternalStore>(
            reinterpret_cast<const std::uint8_t*>(mapped), std::int64_t(size),
            std::static_pointer_cast<void>(holder));
    const QByteArray bytes = holder->readAll();
    return std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(bytes.constData()), std::size_t(bytes.size()));
}

std::vector<QByteArray> blkxDataFromPlist(const QByteArray& xml, QString* error) {
    struct Frame {
        bool resourceForkDict = false;
        bool blkxArray = false;
        bool blkxEntry = false;
        QString pendingKey;
    };
    std::vector<QByteArray> out;
    std::vector<Frame> stack;
    QXmlStreamReader reader(xml);
    while (!reader.atEnd()) {
        reader.readNext();
        if (reader.isStartElement() &&
            (reader.name() == QLatin1String("dict") ||
             reader.name() == QLatin1String("array"))) {
            Frame frame;
            if (!stack.empty()) {
                Frame& parent = stack.back();
                frame.resourceForkDict =
                    reader.name() == QLatin1String("dict") &&
                    parent.pendingKey == QLatin1String("resource-fork");
                frame.blkxArray =
                    reader.name() == QLatin1String("array") && parent.resourceForkDict &&
                    parent.pendingKey == QLatin1String("blkx");
                frame.blkxEntry =
                    reader.name() == QLatin1String("dict") && parent.blkxArray;
                parent.pendingKey.clear();
            }
            stack.push_back(frame);
        } else if (reader.isEndElement() &&
                   (reader.name() == QLatin1String("dict") ||
                    reader.name() == QLatin1String("array"))) {
            if (!stack.empty()) stack.pop_back();
        } else if (reader.isStartElement() && reader.name() == QLatin1String("key")) {
            const QString key = reader.readElementText();
            if (!stack.empty()) stack.back().pendingKey = key;
        } else if (reader.isStartElement() && reader.name() == QLatin1String("data")) {
            const bool isBlkxData = !stack.empty() && stack.back().blkxEntry &&
                                    stack.back().pendingKey == QLatin1String("Data");
            if (isBlkxData) {
                const QByteArray base64 =
                    reader.readElementText().remove(QChar::Space).remove(QChar::LineFeed)
                        .remove(QChar::CarriageReturn).remove(QChar('\t')).toLatin1();
                out.push_back(QByteArray::fromBase64(base64));
                stack.back().pendingKey.clear();
            } else {
                reader.skipCurrentElement();
            }
        }
    }
    if (reader.hasError()) {
        if (error) *error = reader.errorString();
        return std::vector<QByteArray>();
    }
    return out;
}

class BinaryPlistReader {
public:
    explicit BinaryPlistReader(const QByteArray& bytes)
        : bytes_(reinterpret_cast<const std::uint8_t*>(bytes.constData())),
          size_(static_cast<std::size_t>(bytes.size())) {}

    bool blkxData(std::vector<QByteArray>* output) {
        if (!output || size_ < 40 || std::memcmp(bytes_, "bplist00", 8) != 0) return false;
        const std::size_t trailer = size_ - 32;
        offsetSize_ = bytes_[trailer + 6];
        refSize_ = bytes_[trailer + 7];
        objectCount_ = readBe(trailer + 8, 8);
        topObject_ = readBe(trailer + 16, 8);
        offsetTable_ = readBe(trailer + 24, 8);
        if (!validIntegerWidth(offsetSize_) || !validIntegerWidth(refSize_) ||
            !objectCount_ || objectCount_ > size_ || topObject_ >= objectCount_ ||
            offsetTable_ < 8 || offsetTable_ > trailer ||
            objectCount_ > (trailer - offsetTable_) / offsetSize_)
            return false;

        std::uint64_t resourceRef = 0, blkxRef = 0;
        if (!dictionaryValue(topObject_, QStringLiteral("resource-fork"), &resourceRef) ||
            !dictionaryValue(resourceRef, QStringLiteral("blkx"), &blkxRef))
            return false;
        Object array;
        if (!object(blkxRef, &array) || array.type != 0x0a) return false;
        std::vector<QByteArray> decoded;
        for (std::uint64_t i = 0; i < array.count; ++i) {
            std::uint64_t entryRef = 0, dataRef = 0;
            if (!arrayReference(array, i, &entryRef) ||
                !dictionaryValue(entryRef, QStringLiteral("Data"), &dataRef))
                return false;
            Object data;
            if (!object(dataRef, &data) || data.type != 0x04 ||
                data.count > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
                return false;
            decoded.push_back(QByteArray(reinterpret_cast<const char*>(bytes_ + data.payload),
                                         static_cast<int>(data.count)));
        }
        output->swap(decoded);
        return !output->empty();
    }

private:
    struct Object {
        std::uint8_t type = 0;
        std::uint64_t count = 0;
        std::size_t payload = 0;
    };

    static bool validIntegerWidth(std::uint8_t width) {
        return width >= 1 && width <= 8;
    }

    std::uint64_t readBe(std::size_t offset, std::uint8_t width) const {
        if (offset > size_ || width > size_ - offset) return 0;
        std::uint64_t value = 0;
        for (std::uint8_t i = 0; i < width; ++i)
            value = (value << 8) | bytes_[offset + i];
        return value;
    }

    bool objectOffset(std::uint64_t reference, std::size_t* offset) const {
        if (!offset || reference >= objectCount_) return false;
        const std::uint64_t tableEntry = offsetTable_ + reference * offsetSize_;
        if (tableEntry > size_ || offsetSize_ > size_ - tableEntry) return false;
        const std::uint64_t value = readBe(static_cast<std::size_t>(tableEntry), offsetSize_);
        if (value < 8 || value >= offsetTable_) return false;
        *offset = static_cast<std::size_t>(value);
        return true;
    }

    bool readCount(std::size_t* cursor, std::uint8_t info, std::uint64_t* count) const {
        if (!cursor || !count) return false;
        if (info < 15) {
            *count = info;
            return true;
        }
        if (*cursor >= offsetTable_) return false;
        const std::uint8_t marker = bytes_[(*cursor)++];
        if ((marker >> 4) != 1) return false;
        const std::uint8_t power = marker & 0x0f;
        if (power > 3) return false;
        const std::uint8_t width = static_cast<std::uint8_t>(1U << power);
        if (width > offsetTable_ - *cursor) return false;
        *count = readBe(*cursor, width);
        *cursor += width;
        return true;
    }

    bool object(std::uint64_t reference, Object* result) const {
        std::size_t cursor = 0;
        if (!result || !objectOffset(reference, &cursor)) return false;
        const std::uint8_t marker = bytes_[cursor++];
        result->type = marker >> 4;
        if (result->type == 0) return true;
        if (result->type == 1) {
            const std::uint8_t power = marker & 0x0f;
            if (power > 3) return false;
            const std::uint8_t width = static_cast<std::uint8_t>(1U << power);
            if (width > offsetTable_ - cursor) return false;
            result->count = width;
            result->payload = cursor;
            return true;
        }
        if (result->type == 4 || result->type == 5 || result->type == 6 ||
            result->type == 0x0a || result->type == 0x0d) {
            if (!readCount(&cursor, marker & 0x0f, &result->count)) return false;
            result->payload = cursor;
            const std::uint64_t unit = result->type == 6 ? 2 :
                                       (result->type == 0x0a || result->type == 0x0d)
                                           ? refSize_ : 1;
            const std::uint64_t multiplier = result->type == 0x0d ? 2 : 1;
            return result->count <= (offsetTable_ - cursor) / unit / multiplier;
        }
        return false;
    }

    bool arrayReference(const Object& array, std::uint64_t index,
                        std::uint64_t* reference) const {
        if (!reference || array.type != 0x0a || index >= array.count) return false;
        const std::uint64_t offset = array.payload + index * refSize_;
        *reference = readBe(static_cast<std::size_t>(offset), refSize_);
        return *reference < objectCount_;
    }

    bool stringValue(const Object& value, QString* string) const {
        if (!string || (value.type != 5 && value.type != 6)) return false;
        if (value.type == 5) {
            *string = QString::fromLatin1(reinterpret_cast<const char*>(bytes_ + value.payload),
                                          static_cast<int>(value.count));
        } else {
            if (value.count > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
                return false;
            std::vector<ushort> chars(static_cast<std::size_t>(value.count));
            for (std::size_t i = 0; i < chars.size(); ++i)
                chars[i] = static_cast<ushort>(readBe(value.payload + i * 2, 2));
            *string = QString::fromUtf16(chars.data(), static_cast<int>(chars.size()));
        }
        return true;
    }

    bool dictionaryValue(std::uint64_t reference, const QString& key,
                         std::uint64_t* valueReference) const {
        Object dictionary;
        if (!valueReference || !object(reference, &dictionary) || dictionary.type != 0x0d)
            return false;
        const std::uint64_t valuesStart = dictionary.payload + dictionary.count * refSize_;
        for (std::uint64_t i = 0; i < dictionary.count; ++i) {
            const std::uint64_t keyRef = readBe(
                static_cast<std::size_t>(dictionary.payload + i * refSize_), refSize_);
            Object keyObject;
            QString decodedKey;
            if (!object(keyRef, &keyObject) || !stringValue(keyObject, &decodedKey)) return false;
            if (decodedKey == key) {
                *valueReference = readBe(
                    static_cast<std::size_t>(valuesStart + i * refSize_), refSize_);
                return *valueReference < objectCount_;
            }
        }
        return false;
    }

    const std::uint8_t* bytes_;
    std::size_t size_;
    std::uint8_t offsetSize_ = 0;
    std::uint8_t refSize_ = 0;
    std::uint64_t objectCount_ = 0;
    std::uint64_t topObject_ = 0;
    std::uint64_t offsetTable_ = 0;
};

bool parseBlkx(const QByteArray& bytes, BlkxBlock* out) {
    if (!out || bytes.size() < 204) return false;
    std::vector<std::uint8_t> b(reinterpret_cast<const std::uint8_t*>(bytes.constData()),
                               reinterpret_cast<const std::uint8_t*>(bytes.constData()) + bytes.size());
    const std::uint32_t signature = be32(b, 0);
    if (signature != 0x6d697368U || be32(b, 4) != 1) return false;
    out->firstSector = sbe64(b, 8);
    out->sectorCount = sbe64(b, 16);
    out->dataStart = sbe64(b, 24);
    out->checksumType = be32(b, 64);
    out->checksumBits = be32(b, 68);
    out->checksum = be32(b, 72);
    const std::uint32_t runs = be32(b, 200);
    if (runs > 100000 || 204 + std::uint64_t(runs) * 40 > std::uint64_t(bytes.size()))
        return false;
    for (std::uint32_t i = 0; i < runs; ++i) {
        const std::size_t o = 204 + std::size_t(i) * 40;
        fs::DmgRun r;
        r.type = be32(b, o);
        r.sectorStart = sbe64(b, o + 8);
        r.sectorCount = sbe64(b, o + 16);
        r.compOffset = sbe64(b, o + 24);
        r.compLength = sbe64(b, o + 32);
        out->runs.push_back(r);
    }
    return out->firstSector >= 0 && out->sectorCount >= 0 && out->dataStart >= 0;
}

}  // namespace

ModulePtr DmgModule::open(const fs::ByteStorePtr& file, const QString& sourceName) {
    auto module = peare::makeUnique<DmgModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::DMG;
    module->info_.description = QStringLiteral("Apple UDIF disk image");
    if (!file || file->capacity() < 512) {
        module->info_.error = QStringLiteral("Truncated DMG");
        return ModulePtr(std::move(module));
    }

    const std::vector<std::uint8_t> trailer = file->readRange(file->capacity() - 512, 512);
    if (be32(trailer, 0) != 0x6b6f6c79U) {
        module->info_.error = QStringLiteral("Invalid DMG trailer");
        return ModulePtr(std::move(module));
    }
    const std::uint32_t version = be32(trailer, 4);
    const std::uint32_t headerSize = be32(trailer, 8);
    if (version != 4 || headerSize != 512) {
        module->info_.error = QStringLiteral("Unsupported DMG trailer version or size");
        return ModulePtr(std::move(module));
    }
    const std::uint64_t dataForkOffset = be64(trailer, 24);
    const std::uint64_t dataForkLength = be64(trailer, 32);
    const std::uint32_t segmentNumber = be32(trailer, 56);
    const std::uint32_t segmentCount = be32(trailer, 60);
    const std::uint64_t fileSize = std::uint64_t(file->capacity());
    if (dataForkOffset > fileSize || dataForkLength > fileSize - dataForkOffset) {
        module->info_.error = QStringLiteral("Invalid DMG data fork range");
        return ModulePtr(std::move(module));
    }
    if (!checksumIsSupported(trailer, 80, 84)) {
        module->info_.error = QStringLiteral("Unsupported DMG data-fork checksum");
        return ModulePtr(std::move(module));
    }
    if (be32(trailer, 80) == 2 &&
        !verifyCrc32Range(file, dataForkOffset, dataForkLength, be32(trailer, 88))) {
        module->info_.error = QStringLiteral("DMG data-fork checksum mismatch");
        return ModulePtr(std::move(module));
    }
    if (!checksumIsSupported(trailer, 352, 356)) {
        module->info_.error = QStringLiteral("Unsupported DMG master checksum");
        return ModulePtr(std::move(module));
    }
    if (segmentCount > 1 || (segmentNumber != 0 && segmentNumber != 1)) {
        module->info_.error = QStringLiteral("Segmented DMG images are not supported");
        return ModulePtr(std::move(module));
    }
    const std::uint64_t xmlOffset = be64(trailer, 216);
    const std::uint64_t xmlLength = be64(trailer, 224);
    if (xmlLength == 0 || xmlOffset > fileSize || xmlLength > fileSize - xmlOffset ||
        xmlLength > std::uint64_t(std::numeric_limits<int>::max())) {
        module->info_.error = QStringLiteral("Invalid DMG resource fork");
        return ModulePtr(std::move(module));
    }

    const std::vector<std::uint8_t> xmlBytes = file->readRange(std::int64_t(xmlOffset),
                                                               std::int64_t(xmlLength));
    const QByteArray xml(reinterpret_cast<const char*>(xmlBytes.data()),
                         static_cast<int>(xmlBytes.size()));
    QString xmlError;
    std::vector<QByteArray> datas;
    if (xml.startsWith("bplist00")) {
        BinaryPlistReader reader(xml);
        if (!reader.blkxData(&datas))
            xmlError = QStringLiteral("Invalid binary DMG property list");
    } else {
        datas = blkxDataFromPlist(xml, &xmlError);
    }
    if (datas.empty()) {
        module->info_.error =
            xmlError.isEmpty() ? QStringLiteral("No DMG blkx resources found") : xmlError;
        return ModulePtr(std::move(module));
    }
    if (be32(trailer, 352) == 2) {
        std::vector<std::uint8_t> mapChecksums;
        mapChecksums.reserve(datas.size() * 4);
        for (const QByteArray& data : datas) {
            if (data.size() < 76) {
                module->info_.error = QStringLiteral("Truncated DMG blkx checksum");
                return ModulePtr(std::move(module));
            }
            mapChecksums.insert(mapChecksums.end(),
                                reinterpret_cast<const std::uint8_t*>(data.constData()) + 72,
                                reinterpret_cast<const std::uint8_t*>(data.constData()) + 76);
        }
        if (compression::crc32(mapChecksums.data(), mapChecksums.size()) !=
            be32(trailer, 360)) {
            module->info_.error = QStringLiteral("DMG master checksum mismatch");
            return ModulePtr(std::move(module));
        }
    }

    for (std::size_t i = 0; i < datas.size(); ++i) {
        BlkxBlock block;
        if (!parseBlkx(datas[i], &block)) {
            module->resources_.clear();
            module->info_.error = QStringLiteral("Invalid DMG blkx resource %1").arg(i + 1);
            return ModulePtr(std::move(module));
        }
        if (block.sectorCount == 0) continue;
        if (block.runs.empty()) {
            module->resources_.clear();
            module->info_.error = QStringLiteral("DMG blkx resource %1 has no runs").arg(i + 1);
            return ModulePtr(std::move(module));
        }
        bool badRunOffset = false;
        for (fs::DmgRun& run : block.runs) {
            if (!runHasPayload(run.type)) continue;
            if (run.compOffset < 0 || run.compLength < 0 ||
                std::uint64_t(block.dataStart) > dataForkLength ||
                std::uint64_t(run.compOffset) > dataForkLength - std::uint64_t(block.dataStart) ||
                std::uint64_t(run.compLength) > dataForkLength - std::uint64_t(block.dataStart) -
                                                    std::uint64_t(run.compOffset) ||
                run.compOffset > std::numeric_limits<std::int64_t>::max() - block.dataStart ||
                block.dataStart + run.compOffset >
                    std::numeric_limits<std::int64_t>::max() -
                    static_cast<std::int64_t>(dataForkOffset)) {
                badRunOffset = true;
                break;
            }
            run.compOffset += block.dataStart + static_cast<std::int64_t>(dataForkOffset);
        }
        if (badRunOffset || block.firstSector > std::numeric_limits<std::int64_t>::max() / 512 ||
            block.sectorCount > std::numeric_limits<std::int64_t>::max() / 512) {
            module->resources_.clear();
            module->info_.error = QStringLiteral("DMG blkx resource %1 has invalid run bounds")
                                      .arg(i + 1);
            return ModulePtr(std::move(module));
        }
        auto store = std::make_shared<fs::DmgRunStore>(file, block.sectorCount, block.runs);
        if (!store->valid()) {
            module->resources_.clear();
            module->info_.error = QStringLiteral("DMG blkx resource %1: %2")
                                      .arg(i + 1)
                                      .arg(QString::fromStdString(store->error()));
            return ModulePtr(std::move(module));
        }
        const bool supportedBlkxChecksum =
            (block.checksumType == 0 && block.checksumBits == 0) ||
            (block.checksumType == 2 && block.checksumBits == 32);
        if (!supportedBlkxChecksum ||
            (block.checksumType == 2 && !store->verifyChecksum(block.checksum))) {
            module->resources_.clear();
            module->info_.error = block.checksumType == 2
                                      ? QStringLiteral("DMG blkx checksum mismatch")
                                      : QStringLiteral("Unsupported DMG blkx checksum");
            return ModulePtr(std::move(module));
        }

        ResourceEntry entry;
        entry.type = QStringLiteral("DISK_PARTITION");
        entry.isEmbeddedFile = true;
        entry.name = QStringLiteral("UDIF block %1").arg(i + 1);
        entry.language = QStringLiteral("neutral");
        entry.dataOffset = quint64(block.firstSector) * 512;
        entry.dataSize = quint64(block.sectorCount) * 512;
        entry.content = store;
        module->resources_.push_back(std::move(entry));
    }

    if (module->resources_.isEmpty())
        module->info_.error = QStringLiteral("No readable DMG blkx resources found");
    return ModulePtr(std::move(module));
}

ModulePtr DmgModule::open(const QString& filePath) {
    fs::ByteStorePtr file = storeForFile(filePath);
    if (!file) {
        auto module = peare::makeUnique<DmgModule>();
        module->info_.filePath = filePath;
        module->info_.format = ModuleFormat::DMG;
        module->info_.error = QStringLiteral("Cannot open file");
        return ModulePtr(std::move(module));
    }
    return open(file, filePath);
}

}  // namespace peare

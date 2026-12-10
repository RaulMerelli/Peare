#include "Sbl1Module.h"
#include "Compat.h"
#include "../fs/QFileByteStore.h"
#include "../fs/DiscStore.h"

#include <cstdint>
#include <limits>

namespace peare {
namespace {

const std::int64_t kHeaderSize = 80;
const std::uint32_t kCodeword = 0x844bdcd1u;
const std::uint32_t kMagic = 0x73d71034u;
const std::uint32_t kSbl1ImageId = 0x15u;

std::uint32_t readLe32(const QByteArray& data, int offset)
{
    return std::uint32_t(uchar(data.at(offset))) |
        (std::uint32_t(uchar(data.at(offset + 1))) << 8) |
        (std::uint32_t(uchar(data.at(offset + 2))) << 16) |
        (std::uint32_t(uchar(data.at(offset + 3))) << 24);
}

bool headerMatches(const QByteArray& data)
{
    return data.size() >= kHeaderSize &&
        readLe32(data, 0x00) == kCodeword &&
        readLe32(data, 0x04) == kMagic &&
        readLe32(data, 0x08) == kSbl1ImageId &&
        readLe32(data, 0x14) == std::uint32_t(kHeaderSize);
}

void appendSlice(QVector<ResourceEntry>* resources, const fs::ByteStorePtr& source,
                 const QString& type, const QString& name, std::uint64_t offset,
                 std::uint64_t length)
{
    if (length == 0) return;
    ResourceEntry entry;
    entry.type = type;
    entry.name = name;
    entry.format = ModuleFormat::SBL1;
    entry.dataOffset = offset;
    entry.dataSize = length;
    entry.content = std::make_shared<fs::SubStore>(
        source, static_cast<std::int64_t>(offset), static_cast<std::int64_t>(length));
    resources->append(std::move(entry));
}

bool parse(const fs::ByteStorePtr& source, QVector<ResourceEntry>* resources, QString* error)
{
    if (!source || !resources || !source->validate() || source->capacity() < kHeaderSize) {
        *error = QStringLiteral("Qualcomm SBL1 input is shorter than its 80-byte header");
        return false;
    }

    QByteArray header(int(kHeaderSize), '\0');
    if (!source->readExactlyChecked(0,
            reinterpret_cast<std::uint8_t*>(header.data()), header.size())) {
        *error = QStringLiteral("Could not read the Qualcomm SBL1 header");
        return false;
    }
    if (!headerMatches(header)) {
        *error = QStringLiteral("Invalid Qualcomm SBL1 codeword, magic, image ID, or header size");
        return false;
    }

    const std::uint64_t imageSize = readLe32(header, 0x1c);
    const std::uint64_t codeSize = readLe32(header, 0x20);
    const std::uint64_t signatureSize = readLe32(header, 0x28);
    const std::uint64_t certificateSize = readLe32(header, 0x30);
    const std::uint64_t sectionsSize = codeSize + signatureSize + certificateSize;
    const std::uint64_t available = std::uint64_t(source->capacity() - kHeaderSize);

    if (codeSize == 0 || sectionsSize < codeSize || sectionsSize > imageSize ||
        imageSize > available || imageSize > std::uint64_t(std::numeric_limits<std::int64_t>::max())) {
        *error = QStringLiteral("Qualcomm SBL1 image and section lengths exceed the input bounds");
        return false;
    }

    appendSlice(resources, source, QStringLiteral("SBL1_HEADER"),
                QStringLiteral("SBL1 header (80 bytes)"), 0, kHeaderSize);
    appendSlice(resources, source, QStringLiteral("SBL1_CODE"),
                QStringLiteral("SBL1 code"), kHeaderSize, codeSize);
    appendSlice(resources, source, QStringLiteral("SBL1_SIGNATURE"),
                QStringLiteral("OEM signature"), kHeaderSize + codeSize, signatureSize);
    appendSlice(resources, source, QStringLiteral("SBL1_CERTIFICATE_CHAIN"),
                QStringLiteral("OEM certificate chain"),
                kHeaderSize + codeSize + signatureSize, certificateSize);

    const std::uint64_t imagePadding = imageSize - sectionsSize;
    appendSlice(resources, source, QStringLiteral("SBL1_IMAGE_PADDING"),
                QStringLiteral("Image padding"), kHeaderSize + sectionsSize, imagePadding);
    appendSlice(resources, source, QStringLiteral("SBL1_PARTITION_PADDING"),
                QStringLiteral("Trailing partition data"), kHeaderSize + imageSize,
                available - imageSize);
    return true;
}

}  // namespace

bool Sbl1Module::hasHeader(const QByteArray& data)
{
    return headerMatches(data);
}

ModulePtr Sbl1Module::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr Sbl1Module::open(const fs::ByteStorePtr& file, const QString& logicalName)
{
    auto module = peare::makeUnique<Sbl1Module>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::SBL1;
    module->info_.description = QStringLiteral("Qualcomm SBL1 boot image");
    if (!parse(file, &module->resources_, &module->info_.error))
        module->resources_.clear();
    return ModulePtr(std::move(module));
}

}  // namespace peare

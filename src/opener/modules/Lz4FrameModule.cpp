#include "Lz4FrameModule.h"
#include "Compat.h"

#include "../compression/Lz4Block.h"
#include "../compression/third_party/zstd/common/xxhash.h"
#include "../fs/DiscStore.h"
#include "../fs/QFileByteStore.h"

#include <QFileInfo>

#include <limits>
#include <vector>

namespace peare {
namespace {

const std::uint32_t kFrameMagic = 0x184D2204u;
const std::uint32_t kLegacyMagic = 0x184C2102u;
const std::uint32_t kSkippableMagic = 0x184D2A50u;
const std::size_t kLegacyBlockSize = 8u * 1024u * 1024u;
const std::size_t kLegacyCompressedLimit =
    kLegacyBlockSize + kLegacyBlockSize / 255u + 16u;

std::uint32_t readLe32(const std::uint8_t* data)
{
    return std::uint32_t(data[0]) | (std::uint32_t(data[1]) << 8) |
           (std::uint32_t(data[2]) << 16) | (std::uint32_t(data[3]) << 24);
}

std::uint64_t readLe64(const std::uint8_t* data)
{
    std::uint64_t value = 0;
    for (int i = 7; i >= 0; --i) value = (value << 8) | data[i];
    return value;
}

bool isSkippableMagic(std::uint32_t magic)
{
    return (magic & 0xFFFFFFF0u) == kSkippableMagic;
}

QString payloadName(const QString& logicalName)
{
    QString name = QFileInfo(logicalName).fileName();
    if (name.endsWith(QStringLiteral(".lz4"), Qt::CaseInsensitive)) name.chop(4);
    return name.isEmpty() ? QStringLiteral("lz4_payload") : name;
}

bool appendBytes(const std::uint8_t* bytes, std::size_t size,
                 std::vector<std::uint8_t>* output)
{
    if (!output || (size && !bytes) || size > output->max_size() - output->size())
        return false;
    if (size == 0) return true;
    output->insert(output->end(), bytes, bytes + size);
    return true;
}

bool decodeFrame(const std::vector<std::uint8_t>& input, std::size_t* position,
                 std::vector<std::uint8_t>* output)
{
    std::size_t offset = *position;
    if (input.size() - offset < 7 || readLe32(input.data() + offset) != kFrameMagic)
        return false;
    offset += 4;
    const std::size_t descriptorStart = offset;
    const std::uint8_t flags = input[offset++];
    const std::uint8_t blockDescriptor = input[offset++];
    const unsigned blockCode = (blockDescriptor >> 4) & 7u;
    if ((flags >> 6) != 1 || (flags & 0x02u) != 0 ||
        (blockDescriptor & 0x8Fu) != 0 || blockCode < 4 || blockCode > 7)
        return false;

    const bool independent = (flags & 0x20u) != 0;
    const bool blockChecksum = (flags & 0x10u) != 0;
    const bool hasContentSize = (flags & 0x08u) != 0;
    const bool contentChecksum = (flags & 0x04u) != 0;
    const bool hasDictionary = (flags & 0x01u) != 0;
    std::uint64_t expectedContentSize = 0;
    if (hasContentSize) {
        if (input.size() - offset < 8) return false;
        expectedContentSize = readLe64(input.data() + offset);
        offset += 8;
        if (expectedContentSize > std::numeric_limits<std::size_t>::max()) return false;
    }
    if (hasDictionary) {
        if (input.size() - offset < 4) return false;
        offset += 4;
    }
    if (input.size() - offset < 1) return false;
    const std::uint8_t headerChecksum = static_cast<std::uint8_t>(
        (XXH32(input.data() + descriptorStart, offset - descriptorStart, 0) >> 8) & 0xFFu);
    if (input[offset++] != headerChecksum || hasDictionary) return false;

    const std::size_t blockMaximum = std::size_t(1) << (blockCode * 2u + 8u);
    std::vector<std::uint8_t> frameOutput;
    for (;;) {
        if (input.size() - offset < 4) return false;
        const std::uint32_t blockField = readLe32(input.data() + offset);
        offset += 4;
        if (blockField == 0) break;

        const bool uncompressed = (blockField & 0x80000000u) != 0;
        const std::size_t blockSize = blockField & 0x7FFFFFFFu;
        if ((blockSize == 0 && !uncompressed) || blockSize > blockMaximum ||
            blockSize > input.size() - offset)
            return false;
        const std::uint8_t* blockData = input.data() + offset;
        if (blockChecksum) {
            if (input.size() - offset - blockSize < 4) return false;
            if (readLe32(input.data() + offset + blockSize) !=
                XXH32(blockData, blockSize, 0))
                return false;
        }

        const std::size_t outputStart = frameOutput.size();
        if (uncompressed) {
            if (!appendBytes(blockData, blockSize, &frameOutput)) return false;
        } else if (independent) {
            std::vector<std::uint8_t> decodedBlock;
            std::size_t decodedSize = 0;
            if (!appendLz4BlockBounded(blockData, blockSize, &decodedBlock,
                                       blockMaximum, &decodedSize) ||
                !appendBytes(decodedBlock.data(), decodedSize, &frameOutput))
                return false;
        } else {
            std::size_t decodedSize = 0;
            if (!appendLz4BlockBounded(blockData, blockSize, &frameOutput,
                                       blockMaximum, &decodedSize))
                return false;
        }
        if (frameOutput.size() - outputStart > blockMaximum) return false;
        offset += blockSize;
        if (blockChecksum) offset += 4;
    }

    if (hasContentSize && frameOutput.size() != expectedContentSize) return false;
    if (contentChecksum) {
        if (input.size() - offset < 4 ||
            readLe32(input.data() + offset) != XXH32(frameOutput.data(), frameOutput.size(), 0))
            return false;
        offset += 4;
    }
    if (!appendBytes(frameOutput.data(), frameOutput.size(), output)) return false;
    *position = offset;
    return true;
}

bool decodeLegacyFrame(const std::vector<std::uint8_t>& input, std::size_t* position,
                       std::vector<std::uint8_t>* output)
{
    std::size_t offset = *position + 4;
    std::vector<std::uint8_t> frameOutput;
    while (offset < input.size()) {
        if (input.size() - offset < 4) return false;
        const std::uint32_t blockSize = readLe32(input.data() + offset);
        if (blockSize == 0) {
            offset += 4;
            break;
        }
        if (blockSize == kFrameMagic || blockSize == kLegacyMagic ||
            isSkippableMagic(blockSize))
            break;
        if (blockSize > kLegacyCompressedLimit || blockSize > input.size() - offset - 4)
            return false;

        std::vector<std::uint8_t> decodedBlock;
        std::size_t decodedSize = 0;
        if (!appendLz4BlockBounded(input.data() + offset + 4, blockSize,
                                   &decodedBlock, kLegacyBlockSize, &decodedSize) ||
            !appendBytes(decodedBlock.data(), decodedSize, &frameOutput))
            return false;
        offset += 4 + blockSize;
    }
    if (!appendBytes(frameOutput.data(), frameOutput.size(), output)) return false;
    *position = offset;
    return true;
}

bool decodeStream(const std::vector<std::uint8_t>& input,
                  std::vector<std::uint8_t>* output)
{
    if (!output || input.empty()) return false;
    std::vector<std::uint8_t> decoded;
    std::size_t offset = 0;
    while (offset < input.size()) {
        if (input.size() - offset < 4) return false;
        const std::uint32_t magic = readLe32(input.data() + offset);
        if (magic == kFrameMagic) {
            if (!decodeFrame(input, &offset, &decoded)) return false;
        } else if (magic == kLegacyMagic) {
            if (!decodeLegacyFrame(input, &offset, &decoded)) return false;
        } else if (isSkippableMagic(magic)) {
            if (input.size() - offset < 8) return false;
            const std::uint32_t size = readLe32(input.data() + offset + 4);
            if (size > input.size() - offset - 8) return false;
            offset += 8 + size;
        } else {
            return false;
        }
    }
    output->swap(decoded);
    return true;
}

} // namespace

std::unique_ptr<Lz4FrameModule> Lz4FrameModule::open(const QString& filePath)
{
    auto source = std::make_shared<fs::QFileByteStore>(filePath);
    if (!source->validate()) {
        auto module = peare::makeUnique<Lz4FrameModule>();
        module->info_.filePath = filePath;
        module->info_.format = ModuleFormat::LZ4;
        module->info_.error = QStringLiteral("Could not read LZ4 input");
        return module;
    }
    return open(source, filePath);
}

std::unique_ptr<Lz4FrameModule> Lz4FrameModule::open(const fs::ByteStorePtr& source,
                                                    const QString& logicalName)
{
    if (!source || source->capacity() < 0 ||
        std::uint64_t(source->capacity()) > std::numeric_limits<std::size_t>::max()) {
        auto module = peare::makeUnique<Lz4FrameModule>();
        module->info_.filePath = logicalName;
        module->info_.format = ModuleFormat::LZ4;
        module->info_.error = QStringLiteral("Invalid LZ4 byte source");
        return module;
    }
    return open(source->readAll(), logicalName);
}

std::unique_ptr<Lz4FrameModule> Lz4FrameModule::open(const QByteArray& data,
                                                    const QString& logicalName)
{
    const auto* begin = reinterpret_cast<const std::uint8_t*>(data.constData());
    return open(std::vector<std::uint8_t>(begin, begin + data.size()), logicalName);
}

std::unique_ptr<Lz4FrameModule> Lz4FrameModule::open(std::vector<std::uint8_t> data,
                                                    const QString& logicalName)
{
    auto module = peare::makeUnique<Lz4FrameModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::LZ4;
    module->info_.description = QStringLiteral("LZ4 compressed stream");

    std::vector<std::uint8_t> decoded;
    if (!decodeStream(data, &decoded)) {
        module->info_.error = QStringLiteral("Invalid, truncated, or unsupported LZ4 stream");
        return module;
    }

    ResourceEntry entry;
    entry.type = QStringLiteral("LZ4_FILE");
    entry.name = payloadName(logicalName);
    entry.language = QStringLiteral("neutral");
    entry.dataSize = quint64(decoded.size());
    entry.format = ModuleFormat::LZ4;
    entry.hierarchyPath = QStringList() << entry.name;
    entry.isEmbeddedFile = true;
    entry.content = std::make_shared<fs::MemoryStore>(std::move(decoded));
    module->resources_.push_back(std::move(entry));
    return module;
}

} // namespace peare

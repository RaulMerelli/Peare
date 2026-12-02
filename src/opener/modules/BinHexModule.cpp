#include "BinHexModule.h"

#include "../fs/QFileByteStore.h"

#include <QTextCodec>
#include <limits>
#include <memory>
#include <vector>

namespace peare {
namespace {

const char kAlphabet[] = "!\"#$%&'()*+,-012345689@ABCDEFGHIJKLMNPQRSTUVXYZ[`abcdefhijklmpqr";
const std::size_t kMaxInputSize = std::size_t(std::numeric_limits<int>::max());

quint16 readBe16(const std::vector<std::uint8_t>& data, std::size_t offset)
{
    return quint16(data[offset] << 8) | quint16(data[offset + 1]);
}

quint32 readBe32(const std::vector<std::uint8_t>& data, std::size_t offset)
{
    return (quint32(data[offset]) << 24) | (quint32(data[offset + 1]) << 16) |
           (quint32(data[offset + 2]) << 8) | quint32(data[offset + 3]);
}

quint16 crc16(const std::vector<std::uint8_t>& data, std::size_t offset,
              std::size_t length)
{
    quint16 crc = 0;
    for (std::size_t i = offset; i < offset + length; ++i) {
        crc ^= quint16(data[i]) << 8;
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 0x8000u) ? quint16((crc << 1) ^ 0x1021u) : quint16(crc << 1);
    }
    return crc;
}

int alphabetValue(unsigned char value)
{
    for (int i = 0; i < 64; ++i) {
        if (static_cast<unsigned char>(kAlphabet[i]) == value)
            return i;
    }
    return -1;
}

bool isWhitespace(unsigned char value)
{
    return value == ' ' || value == '\t' || value == '\r' || value == '\n';
}

bool decodeHqx(const std::vector<std::uint8_t>& input, bool requireTerminator,
               std::vector<std::uint8_t>* decoded)
{
    if (!decoded) return false;
    std::size_t position = 0;
    while (position < input.size() && input[position] != ':') ++position;
    if (position == input.size()) return false;
    ++position;

    std::vector<std::uint8_t> result;
    result.reserve((input.size() / 4) * 3 + ((input.size() % 4) * 3) / 4);
    unsigned int bits = 0;
    unsigned int accumulator = 0;
    bool terminated = false;
    while (position < input.size()) {
        const unsigned char value = input[position++];
        if (value == ':') {
            terminated = true;
            break;
        }
        if (isWhitespace(value)) continue;
        const int sextet = alphabetValue(value);
        if (sextet < 0) return false;
        accumulator = (accumulator << 6) | unsigned(sextet);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            result.push_back(std::uint8_t(accumulator >> bits));
            accumulator &= bits ? ((1u << bits) - 1u) : 0u;
        }
    }
    if ((requireTerminator && (!terminated || bits == 6)) ||
        (terminated && accumulator != 0))
        return false;
    if (terminated) {
        while (position < input.size()) {
            if (!isWhitespace(input[position++])) return false;
        }
    }
    *decoded = std::move(result);
    return true;
}

class RleReader {
public:
    explicit RleReader(const std::vector<std::uint8_t>& input)
        : input_(input) {}

    bool next(std::uint8_t* value)
    {
        if (!value) return false;
        while (position_ < input_.size()) {
            if (repeatCount_ != 0) {
                --repeatCount_;
                *value = previous_;
                return true;
            }
            const std::uint8_t current = input_[position_++];
            if (current != 0x90) {
                previous_ = current;
                havePrevious_ = true;
                *value = current;
                return true;
            }
            if (position_ == input_.size()) return false;
            const std::uint8_t count = input_[position_++];
            if (count == 0) {
                previous_ = 0x90;
                havePrevious_ = true;
                *value = previous_;
                return true;
            }
            if (!havePrevious_) return false;
            repeatCount_ = unsigned(count - 1);
        }
        return false;
    }

    bool exhausted() const { return position_ == input_.size() && repeatCount_ == 0; }

private:
    const std::vector<std::uint8_t>& input_;
    std::size_t position_ = 0;
    unsigned repeatCount_ = 0;
    std::uint8_t previous_ = 0;
    bool havePrevious_ = false;
};

struct HeaderInfo {
    std::size_t headerSize = 0;
    std::size_t dataOffset = 0;
    std::size_t dataLength = 0;
    std::size_t resourceOffset = 0;
    std::size_t resourceLength = 0;
    QString fileName;
};

bool readHeader(RleReader* reader, std::vector<std::uint8_t>* bytes, HeaderInfo* info)
{
    if (!reader || !bytes || !info) return false;
    std::uint8_t nameLength = 0;
    if (!reader->next(&nameLength) || nameLength == 0 || nameLength > 63)
        return false;
    const std::size_t headerSize = std::size_t(nameLength) + 22;
    bytes->reserve(headerSize);
    bytes->push_back(nameLength);
    while (bytes->size() < headerSize) {
        std::uint8_t value = 0;
        if (!reader->next(&value)) return false;
        bytes->push_back(value);
    }

    const std::size_t versionOffset = std::size_t(nameLength) + 1;
    const std::size_t crcOffset = std::size_t(nameLength) + 20;
    if ((*bytes)[versionOffset] != 0 ||
        crc16(*bytes, 0, crcOffset) != readBe16(*bytes, crcOffset))
        return false;

    HeaderInfo parsed;
    parsed.headerSize = headerSize;
    const std::size_t dataLengthOffset = std::size_t(nameLength) + 12;
    const std::size_t resourceLengthOffset = std::size_t(nameLength) + 16;
    const quint32 dataLength = readBe32(*bytes, dataLengthOffset);
    const quint32 resourceLength = readBe32(*bytes, resourceLengthOffset);
    const std::uint64_t total = std::uint64_t(headerSize) + dataLength + 2u +
                                resourceLength + 2u;
    if (total > kMaxInputSize) return false;
    parsed.dataOffset = headerSize;
    parsed.dataLength = dataLength;
    parsed.resourceOffset = parsed.dataOffset + parsed.dataLength + 2;
    parsed.resourceLength = resourceLength;
    const QByteArray rawName(reinterpret_cast<const char*>(bytes->data() + 1), nameLength);
    QTextCodec* macRoman = QTextCodec::codecForName("macintosh");
    parsed.fileName = macRoman ? macRoman->toUnicode(rawName) : QString::fromLatin1(rawName);
    *info = parsed;
    return true;
}

bool decodeFile(const fs::ByteStorePtr& source, std::vector<std::uint8_t>* decoded,
                HeaderInfo* info)
{
    if (!source || !decoded || !info || !source->validate() || source->capacity() <= 0 ||
        std::uint64_t(source->capacity()) > kMaxInputSize)
        return false;
    std::vector<std::uint8_t> input(std::size_t(source->capacity()));
    if (!source->copyTo(input.data(), input.size())) return false;

    std::vector<std::uint8_t> hqx;
    if (!decodeHqx(input, true, &hqx)) return false;
    RleReader reader(hqx);
    std::vector<std::uint8_t> result;
    HeaderInfo parsed;
    if (!readHeader(&reader, &result, &parsed)) return false;
    const std::uint64_t total = std::uint64_t(parsed.headerSize) + parsed.dataLength + 2u +
                                parsed.resourceLength + 2u;
    result.reserve(std::size_t(total));
    while (result.size() < total) {
        std::uint8_t value = 0;
        if (!reader.next(&value)) return false;
        result.push_back(value);
    }
    if (!reader.exhausted()) return false;

    const std::size_t dataCrcOffset = parsed.dataOffset + parsed.dataLength;
    const std::size_t resourceCrcOffset = parsed.resourceOffset + parsed.resourceLength;
    if (crc16(result, parsed.dataOffset, parsed.dataLength) !=
            readBe16(result, dataCrcOffset) ||
        crc16(result, parsed.resourceOffset, parsed.resourceLength) !=
            readBe16(result, resourceCrcOffset))
        return false;
    *decoded = std::move(result);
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

} // namespace

bool BinHexModule::hasHeader(const QByteArray& data)
{
    if (data.isEmpty()) return false;
    std::vector<std::uint8_t> input(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                    reinterpret_cast<const std::uint8_t*>(data.constData()) +
                                        data.size());
    std::vector<std::uint8_t> hqx;
    if (!decodeHqx(input, false, &hqx)) return false;
    RleReader reader(hqx);
    std::vector<std::uint8_t> header;
    HeaderInfo info;
    return readHeader(&reader, &header, &info);
}

ModulePtr BinHexModule::open(const QString& filePath)
{
    return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
}

ModulePtr BinHexModule::open(const QByteArray& data, const QString& sourceName)
{
    fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    return open(source, sourceName);
}

ModulePtr BinHexModule::open(const fs::ByteStorePtr& source, const QString& sourceName)
{
    std::unique_ptr<BinHexModule> module(new BinHexModule());
    module->info_.filePath = sourceName;
    std::vector<std::uint8_t> decoded;
    HeaderInfo header;
    if (!decodeFile(source, &decoded, &header)) {
        module->info_.error = QStringLiteral("Invalid or unsupported BinHex 4.0 file");
        return ModulePtr(module.release());
    }

    fs::ByteStorePtr data = std::make_shared<fs::MemoryStore>(std::move(decoded));
    module->info_.format = ModuleFormat::BINHEX;
    module->info_.description = QStringLiteral("BinHex 4.0; %1").arg(header.fileName);
    appendEntry(&module->resources_, data, QStringLiteral("Header"),
                QStringLiteral("BINHEX_HEADER"), 0, header.headerSize, false);
    if (header.dataLength != 0)
        appendEntry(&module->resources_, data, QStringLiteral("Data Fork"),
                    QStringLiteral("BINHEX_DATA_FORK"), header.dataOffset,
                    header.dataLength, true);
    if (header.resourceLength != 0)
        appendEntry(&module->resources_, data, QStringLiteral("Resource Fork"),
                    QStringLiteral("BINHEX_RESOURCE_FORK"), header.resourceOffset,
                    header.resourceLength, true);
    return ModulePtr(module.release());
}

} // namespace peare

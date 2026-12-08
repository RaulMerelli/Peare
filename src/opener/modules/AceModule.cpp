#include "AceModule.h"
#include "AceBlowfishConstants.h"
#include "Compat.h"
#include "../compression/Crc32.h"
#include "../fs/QFileByteStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace peare {
namespace {

const std::size_t kMaxHeaderSize = 65535;
const std::size_t kMaxEntries = 1000000;
const std::uint16_t kFlagAddSize = 1U << 0;
const std::uint16_t kFlag64Bit = 1U << 2;
const std::uint16_t kFlagAdvert = 1U << 12;
const std::uint16_t kFlagSolid = 1U << 15;
const std::uint16_t kFlagDir = 1U << 4;
const std::uint16_t kFlagContinuedPrevious = 1U << 12;
const std::uint16_t kFlagContinuedNext = 1U << 13;
const std::uint16_t kFlagPassword = 1U << 14;

struct HeaderBlock {
    std::uint16_t type = 0;
    std::uint16_t flags = 0;
    std::vector<std::uint8_t> body;
    std::uint64_t dataOffset = 0;
    std::uint64_t dataSize = 0;
    std::uint64_t nextOffset = 0;
};

struct AceSegment {
    AceSegment(const fs::ByteStorePtr& source, std::uint64_t offset, std::uint64_t size)
        : file(source), dataOffset(offset), packedSize(size) {}

    fs::ByteStorePtr file;
    std::uint64_t dataOffset;
    std::uint64_t packedSize;
};

struct AceEntry {
    QStringList path;
    std::vector<AceSegment> segments;
    std::uint64_t packedSize = 0;
    std::uint64_t unpackedSize = 0;
    std::uint64_t dataOffset = 0;
    std::uint32_t crc = 0;
    std::uint32_t attributes = 0;
    std::uint16_t params = 0;
    std::uint16_t flags = 0;
    std::uint8_t method = 0;
    std::uint8_t quality = 0;
    bool directory = false;
    bool solid = false;
    bool encrypted = false;
};

std::uint16_t read16(const std::uint8_t* p)
{
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t read32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t read64(const std::uint8_t* p)
{
    return std::uint64_t(read32(p)) | (std::uint64_t(read32(p + 4)) << 32);
}

std::uint16_t aceCrc16(const std::uint8_t* data, std::size_t size)
{
    return std::uint16_t(~compression::crc32(data, size));
}

fs::ByteStorePtr storeForFile(const QString& path)
{
    auto holder = std::make_shared<QFile>(path);
    if (!holder->open(QIODevice::ReadOnly)) return nullptr;
    const qint64 size = holder->size();
    uchar* mapped = size > 0 ? holder->map(0, size) : nullptr;
    if (mapped)
        return std::make_shared<fs::ExternalStore>(
            reinterpret_cast<const std::uint8_t*>(mapped), std::int64_t(size),
            std::static_pointer_cast<void>(holder));
    auto source = std::make_shared<fs::QFileByteStore>(path);
    return source->validate() ? source : fs::ByteStorePtr();
}

QStringList decodePath(const std::vector<std::uint8_t>& raw)
{
    const auto nul = std::find(raw.begin(), raw.end(), std::uint8_t(0));
    const int length = int(nul - raw.begin());
    static const ushort cp437High[128] = {
        0x00C7,0x00FC,0x00E9,0x00E2,0x00E4,0x00E0,0x00E5,0x00E7,
        0x00EA,0x00EB,0x00E8,0x00EF,0x00EE,0x00EC,0x00C4,0x00C5,
        0x00C9,0x00E6,0x00C6,0x00F4,0x00F6,0x00F2,0x00FB,0x00F9,
        0x00FF,0x00D6,0x00DC,0x00A2,0x00A3,0x00A5,0x20A7,0x0192,
        0x00E1,0x00ED,0x00F3,0x00FA,0x00F1,0x00D1,0x00AA,0x00BA,
        0x00BF,0x2310,0x00AC,0x00BD,0x00BC,0x00A1,0x00AB,0x00BB,
        0x2591,0x2592,0x2593,0x2502,0x2524,0x2561,0x2562,0x2556,
        0x2555,0x2563,0x2551,0x2557,0x255D,0x255C,0x255B,0x2510,
        0x2514,0x2534,0x252C,0x251C,0x2500,0x253C,0x255E,0x255F,
        0x255A,0x2554,0x2569,0x2566,0x2560,0x2550,0x256C,0x2567,
        0x2568,0x2564,0x2565,0x2559,0x2558,0x2552,0x2553,0x256B,
        0x256A,0x2518,0x250C,0x2588,0x2584,0x258C,0x2590,0x2580,
        0x03B1,0x00DF,0x0393,0x03C0,0x03A3,0x03C3,0x00B5,0x03C4,
        0x03A6,0x0398,0x03A9,0x03B4,0x221E,0x03C6,0x03B5,0x2229,
        0x2261,0x00B1,0x2265,0x2264,0x2320,0x2321,0x00F7,0x2248,
        0x00B0,0x2219,0x00B7,0x221A,0x207F,0x00B2,0x25A0,0x00A0
    };
    QString path;
    path.reserve(length);
    for (int i = 0; i < length; ++i) {
        const std::uint8_t value = raw[std::size_t(i)];
        path.append(QChar(value < 0x80 ? value : cp437High[value - 0x80]));
    }
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QStringList result;
    const QString forbidden = QStringLiteral("<>:\"|?*");
    for (QString part : path.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (part == QStringLiteral(".")) continue;
        if (part == QStringLiteral("..")) part = QStringLiteral("_");
        for (QChar& c : part)
            if (c.unicode() < 0x20 || forbidden.contains(c)) c = QLatin1Char('_');
        if (!part.isEmpty()) result.push_back(part);
    }
    return result;
}

std::uint64_t findMainHeader(const fs::ByteStorePtr& file)
{
    if (!file || file->capacity() < 34) return std::numeric_limits<std::uint64_t>::max();
    const std::size_t probeSize = static_cast<std::size_t>(std::min<std::int64_t>(
        file->capacity(), 1024 * 1024));
    const std::vector<std::uint8_t> probe = file->readRange(0, probeSize);
    for (std::size_t magic = 7; magic + 7 <= probe.size(); ++magic) {
        if (std::memcmp(probe.data() + magic, "**ACE**", 7) != 0 || magic < 7) continue;
        const std::size_t offset = magic - 7;
        if (offset + 4 > probe.size()) continue;
        const std::uint16_t size = read16(probe.data() + offset + 2);
        if (size < 27 || offset + 4 + size > probe.size()) continue;
        if (probe[offset + 4] != 0 ||
            aceCrc16(probe.data() + offset + 4, size) != read16(probe.data() + offset))
            continue;
        return offset;
    }
    return std::numeric_limits<std::uint64_t>::max();
}

bool readHeader(const fs::ByteStorePtr& file, std::uint64_t offset,
                HeaderBlock* header, bool* end)
{
    if (!file || !header || !end || offset > std::uint64_t(file->capacity()) ||
        std::uint64_t(file->capacity()) - offset < 4) return false;
    const std::vector<std::uint8_t> prefix = file->readRange(
        static_cast<std::int64_t>(offset), 4);
    if (prefix.size() != 4) return false;
    const std::uint16_t expectedCrc = read16(prefix.data());
    const std::uint16_t size = read16(prefix.data() + 2);
    if (size == 0) {
        *end = true;
        header->nextOffset = offset + 4;
        return true;
    }
    if (size < 3 || size > kMaxHeaderSize ||
        std::uint64_t(file->capacity()) - offset - 4 < size) return false;
    header->body = file->readRange(static_cast<std::int64_t>(offset + 4), size);
    if (header->body.size() != size ||
        aceCrc16(header->body.data(), header->body.size()) != expectedCrc) return false;
    header->type = header->body[0];
    header->flags = read16(header->body.data() + 1);
    header->dataOffset = offset + 4 + size;
    header->nextOffset = header->dataOffset;
    header->dataSize = 0;
    if (header->type == 0 && (header->flags & kFlagAddSize)) return false;
    if (header->type == 1 || header->type == 3) {
        if (!(header->flags & kFlagAddSize) || header->body.size() < 23) return false;
        const bool is64 = (header->flags & kFlag64Bit) != 0;
        if (is64 != (header->type == 3)) return false;
        const std::size_t wide = is64 ? 16 : 8;
        if (header->body.size() < 3 + wide + 20) return false;
        header->dataSize = is64 ? read64(header->body.data() + 3)
                                : read32(header->body.data() + 3);
        if (header->dataSize > std::uint64_t(file->capacity()) - header->dataOffset)
            return false;
        header->nextOffset += header->dataSize;
    } else if (header->type == 2 || header->type == 4 || header->type == 5) {
        if (!(header->flags & kFlagAddSize)) return false;
        const bool is64 = (header->flags & kFlag64Bit) != 0;
        if (is64 != (header->type != 2)) return false;
        const std::size_t width = is64 ? 8 : 4;
        if (header->body.size() < 3 + width) return false;
        header->dataSize = is64 ? read64(header->body.data() + 3)
                                : read32(header->body.data() + 3);
        if (header->dataSize > std::uint64_t(file->capacity()) - header->dataOffset)
            return false;
        header->nextOffset += header->dataSize;
    } else if (header->flags & kFlagAddSize) {
        const bool is64 = (header->flags & kFlag64Bit) != 0;
        const std::size_t width = is64 ? 8 : 4;
        if (header->body.size() < 3 + width) return false;
        header->dataSize = is64 ? read64(header->body.data() + 3)
                                : read32(header->body.data() + 3);
        if (header->dataSize > std::uint64_t(file->capacity()) - header->dataOffset)
            return false;
        header->nextOffset += header->dataSize;
    }
    *end = false;
    return true;
}

bool parseArchive(const fs::ByteStorePtr& file, std::uint64_t headerOffset,
                  std::vector<AceEntry>* entries, bool* ace20, bool* solid,
                  bool* multivolume, unsigned* volumeNumber)
{
    if (!file || !entries || !ace20 || !solid || !multivolume || !volumeNumber)
        return false;
    HeaderBlock main;
    bool end = false;
    if (!readHeader(file, headerOffset, &main, &end) || end || main.type != 0 ||
        main.body.size() < 27 || std::memcmp(main.body.data() + 3, "**ACE**", 7) != 0)
        return false;
    *ace20 = (main.flags & (1U << 8)) != 0;
    *solid = (main.flags & kFlagSolid) != 0;
    *multivolume = (main.flags & (1U << 11)) != 0;
    *volumeNumber = main.body[13];
    const std::size_t advertOffset = 3 + 23;
    if (advertOffset >= main.body.size()) return false;
    const std::size_t advertSize = main.body[advertOffset];
    if (advertSize > main.body.size() - advertOffset - 1) return false;
    if (((main.flags & kFlagAdvert) != 0) != (advertSize != 0)) return false;

    std::uint64_t offset = main.nextOffset;
    while (offset < std::uint64_t(file->capacity())) {
        HeaderBlock header;
        if (!readHeader(file, offset, &header, &end)) return false;
        if (end) return true;
        offset = header.nextOffset;
        if (header.type != 1 && header.type != 3) continue;
        const std::size_t wide = header.type == 3 ? 16 : 8;
        const std::size_t fixed = 3 + wide;
        if (header.body.size() < fixed + 20) return false;
        const std::uint8_t* p = header.body.data() + fixed;
        AceEntry entry;
        entry.packedSize = header.type == 3
            ? read64(header.body.data() + 3) : read32(header.body.data() + 3);
        entry.unpackedSize = header.type == 3
            ? read64(header.body.data() + 11) : read32(header.body.data() + 7);
        if (entry.packedSize != header.dataSize ||
            entry.packedSize > std::uint64_t(std::numeric_limits<std::int64_t>::max()) ||
            entry.unpackedSize > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
            return false;
        entry.dataOffset = header.dataOffset;
        entry.segments.push_back({file, header.dataOffset, entry.packedSize});
        entry.attributes = read32(p + 4);
        entry.crc = read32(p + 8);
        entry.method = p[12];
        entry.quality = p[13];
        entry.params = read16(p + 14);
        const std::size_t nameLength = read16(p + 18);
        const std::size_t nameOffset = fixed + 20;
        if (nameLength > header.body.size() - nameOffset) return false;
        std::vector<std::uint8_t> name(header.body.begin() + nameOffset,
                                       header.body.begin() + nameOffset + nameLength);
        entry.path = decodePath(name);
        if (entry.path.isEmpty()) return false;
        entry.flags = header.flags;
        entry.directory = (entry.attributes & kFlagDir) != 0;
        entry.solid = (header.flags & kFlagSolid) != 0;
        entry.encrypted = (header.flags & kFlagPassword) != 0;
        if (entries->size() >= kMaxEntries) return false;
        entries->push_back(std::move(entry));
        if (offset > std::uint64_t(file->capacity())) return false;
    }
    return true;
}

bool mergeVolumeEntries(const std::vector<std::vector<AceEntry>>& volumes,
                        bool allowLeadingContinuation,
                        std::vector<AceEntry>* merged)
{
    if (!merged) return false;
    merged->clear();
    bool pending = false;
    bool skippingLeading = allowLeadingContinuation;
    for (const std::vector<AceEntry>& volume : volumes) {
        for (const AceEntry& entry : volume) {
            const bool continuesPrevious = (entry.flags & kFlagContinuedPrevious) != 0;
            const bool continuesNext = (entry.flags & kFlagContinuedNext) != 0;
            if (skippingLeading && continuesPrevious && !pending) {
                if (!continuesNext) skippingLeading = false;
                continue;
            }
            skippingLeading = false;
            if (continuesPrevious) {
                if (!pending || merged->empty()) return false;
                AceEntry& first = merged->back();
                bool samePath = first.path.size() == entry.path.size();
                for (int i = 0; samePath && i < first.path.size(); ++i)
                    samePath = first.path.at(i) == entry.path.at(i);
                if (!samePath || first.method != entry.method ||
                    first.params != entry.params || first.encrypted != entry.encrypted ||
                    first.directory != entry.directory ||
                    entry.packedSize > std::numeric_limits<std::uint64_t>::max() -
                                           first.packedSize)
                    return false;
                first.segments.insert(first.segments.end(), entry.segments.begin(),
                                      entry.segments.end());
                first.packedSize += entry.packedSize;
                first.crc = entry.crc;
                first.flags = static_cast<std::uint16_t>(
                    (first.flags & ~kFlagContinuedNext) | (entry.flags & kFlagContinuedNext));
                pending = continuesNext;
                continue;
            }
            if (pending) return false;
            if (merged->size() >= kMaxEntries) return false;
            merged->push_back(entry);
            pending = continuesNext;
        }
    }
    return !pending;
}

QString nextVolumePath(const QString& path, unsigned currentVolume)
{
    QFileInfo info(path);
    QString suffix = info.suffix();
    QString base = info.completeBaseName();
    if (suffix.compare(QStringLiteral("ace"), Qt::CaseInsensitive) == 0) {
        suffix = QStringLiteral("c00");
    } else if (suffix.size() == 3 && suffix.left(1).compare(
                   QStringLiteral("c"), Qt::CaseInsensitive) == 0) {
        bool ok = false;
        const unsigned number = suffix.mid(1).toUInt(&ok);
        if (!ok || number + 1 != currentVolume) return QString();
        suffix = QStringLiteral("c%1").arg(currentVolume, 2, 10, QLatin1Char('0'));
    } else {
        return QString();
    }
    const QString candidate = info.dir().filePath(base + QLatin1Char('.') + suffix);
    if (QFileInfo::exists(candidate)) return candidate;
    const QString upperCandidate = info.dir().filePath(
        base + QLatin1Char('.') + suffix.toUpper());
    return QFileInfo::exists(upperCandidate) ? upperCandidate : QString();
}

class BitReader {
public:
    explicit BitReader(const std::vector<std::uint8_t>& bytes) : words_()
    {
        if (bytes.size() % 4 != 0) throw std::runtime_error("ACE bitstream is not word aligned");
        words_.reserve(bytes.size() / 4);
        for (std::size_t i = 0; i < bytes.size(); i += 4)
            words_.push_back(read32(bytes.data() + i));
    }

    std::uint32_t read(unsigned count)
    {
        if (count > 31 || position_ + count > words_.size() * 32)
            throw std::runtime_error("truncated ACE bitstream");
        std::uint32_t value = 0;
        while (count) {
            const unsigned inWord = unsigned(position_ & 31U);
            const unsigned take = std::min(count, 32U - inWord);
            const unsigned shift = 32U - inWord - take;
            const std::uint32_t mask = take == 32 ? 0xFFFFFFFFU : ((1U << take) - 1U);
            value = (value << take) | ((words_[position_ >> 5] >> shift) & mask);
            position_ += take;
            count -= take;
        }
        return value;
    }

    std::uint32_t peek(unsigned count)
    {
        if (count > 31) throw std::runtime_error("invalid ACE lookahead width");
        std::uint32_t value = 0;
        const std::size_t totalBits = words_.size() * 32;
        for (unsigned i = 0; i < count; ++i) {
            value <<= 1;
            const std::size_t at = position_ + i;
            if (at < totalBits)
                value |= (words_[at >> 5] >> (31U - unsigned(at & 31U))) & 1U;
        }
        return value;
    }

    void skip(unsigned count)
    {
        if (position_ + count > words_.size() * 32)
            throw std::runtime_error("truncated ACE bitstream");
        position_ += count;
    }

    std::uint32_t knownWidth(unsigned width)
    {
        if (width < 2) return width;
        --width;
        return read(width) + (1U << width);
    }

    std::int32_t rice(unsigned remainderBits, bool isSigned)
    {
        if (remainderBits > 31) throw std::runtime_error("invalid ACE Rice width");
        std::uint32_t value = remainderBits ? read(remainderBits) : 0;
        while (read(1)) {
            if (value > (std::numeric_limits<std::uint32_t>::max() >> remainderBits) - 1)
                throw std::runtime_error("ACE Rice value overflow");
            value += 1U << remainderBits;
        }
        if (!isSigned) {
            if (value > std::uint32_t(std::numeric_limits<std::int32_t>::max()))
                throw std::runtime_error("ACE Rice value out of range");
            return static_cast<std::int32_t>(value);
        }
        return (value & 1U) ? -static_cast<std::int32_t>(value >> 1) - 1
                            : static_cast<std::int32_t>(value >> 1);
    }

private:
    std::vector<std::uint32_t> words_;
    std::size_t position_ = 0;
};

struct HuffmanTree {
    std::vector<std::uint16_t> table;
    std::vector<std::uint8_t> lengths;
    unsigned maxWidth = 0;

    std::uint16_t symbol(BitReader* bits) const
    {
        const std::uint16_t value = table.at(bits->peek(maxWidth));
        const unsigned width = lengths.at(value);
        if (!width || width > maxWidth) throw std::runtime_error("invalid ACE Huffman code");
        bits->skip(width);
        return value;
    }
};

void quickSortWidths(std::vector<unsigned>* widths, std::vector<std::uint16_t>* symbols,
                     int left, int right)
{
    int lo = left;
    int hi = right;
    const unsigned pivot = (*widths)[right];
    for (;;) {
        while ((*widths)[lo] > pivot) ++lo;
        while ((*widths)[hi] < pivot) --hi;
        if (lo <= hi) {
            std::swap((*widths)[lo], (*widths)[hi]);
            std::swap((*symbols)[lo], (*symbols)[hi]);
            ++lo;
            --hi;
        }
        if (lo >= hi) break;
    }
    if (left < hi) {
        if (left < hi - 1) {
            quickSortWidths(widths, symbols, left, hi);
        } else if ((*widths)[left] < (*widths)[hi]) {
            std::swap((*widths)[left], (*widths)[hi]);
            std::swap((*symbols)[left], (*symbols)[hi]);
        }
    }
    if (right > lo) {
        if (lo < right - 1) {
            quickSortWidths(widths, symbols, lo, right);
        } else if ((*widths)[lo] < (*widths)[right]) {
            std::swap((*widths)[lo], (*widths)[right]);
            std::swap((*symbols)[lo], (*symbols)[right]);
        }
    }
}

HuffmanTree makeTree(const std::vector<unsigned>& lengths, unsigned maxWidth)
{
    HuffmanTree tree;
    tree.lengths.reserve(lengths.size());
    for (unsigned width : lengths) tree.lengths.push_back(static_cast<std::uint8_t>(width));
    tree.maxWidth = maxWidth;
    if (lengths.empty() || maxWidth == 0 || maxWidth > 15)
        throw std::runtime_error("invalid ACE Huffman dimensions");

    std::vector<unsigned> sortedWidths = lengths;
    std::vector<std::uint16_t> symbols(lengths.size());
    for (std::size_t i = 0; i < symbols.size(); ++i)
        symbols[i] = static_cast<std::uint16_t>(i);
    quickSortWidths(&sortedWidths, &symbols, 0, int(sortedWidths.size() - 1));

    std::size_t used = 0;
    while (used < sortedWidths.size() && sortedWidths[used] != 0) ++used;
    if (used < 2) {
        tree.lengths[symbols[0]] = 1;
        if (used == 0) ++used;
    }
    const std::size_t tableSize = std::size_t(1) << maxWidth;
    tree.table.reserve(tableSize);
    for (std::size_t i = used; i > 0; --i) {
        const unsigned width = sortedWidths[i - 1];
        if (width > maxWidth) throw std::runtime_error("ACE Huffman code is too long");
        const std::size_t repeat = std::size_t(1) << (maxWidth - width);
        if (repeat > tableSize - tree.table.size())
            throw std::runtime_error("oversubscribed ACE Huffman tree");
        tree.table.insert(tree.table.end(), repeat, symbols[i - 1]);
    }
    return tree;
}

HuffmanTree readTree(BitReader* bits, unsigned maxWidth, unsigned numberOfCodes)
{
    std::size_t numberOfWidths = bits->read(9) + 1;
    numberOfWidths = std::min<std::size_t>(numberOfWidths, numberOfCodes + 1);
    const unsigned lowerWidth = bits->read(4);
    const unsigned upperWidth = bits->read(4);
    std::vector<unsigned> widthLengths(upperWidth + 1);
    for (unsigned& width : widthLengths) width = bits->read(3);
    const HuffmanTree widthTree = makeTree(widthLengths, 7);

    std::vector<unsigned> widths;
    widths.reserve(numberOfWidths);
    while (widths.size() < numberOfWidths) {
        const unsigned symbol = widthTree.symbol(bits);
        if (symbol < upperWidth) {
            widths.push_back(symbol);
        } else {
            const std::size_t run = std::min<std::size_t>(bits->read(4) + 4,
                                                          numberOfWidths - widths.size());
            widths.insert(widths.end(), run, 0);
        }
    }
    if (upperWidth) {
        for (std::size_t i = 1; i < widths.size(); ++i)
            widths[i] = (widths[i] + widths[i - 1]) % upperWidth;
    }
    for (unsigned& width : widths)
        if (width) width += lowerWidth;
    return makeTree(widths, maxWidth);
}

struct Lz77State {
    std::array<std::uint32_t, 4> distances = {{0, 0, 0, 0}};
    std::uint32_t symbolsLeft = 0;
    HuffmanTree mainTree;
    HuffmanTree lengthTree;
};

struct AceMode {
    unsigned type = 0;
    unsigned deltaDistance = 0;
    std::uint32_t deltaLength = 0;
    unsigned exeMode = 0;
};

bool readMode(BitReader* bits, AceMode* mode)
{
    if (!bits || !mode) return false;
    mode->type = bits->read(8);
    if (mode->type == 1) {
        mode->deltaDistance = bits->read(8);
        mode->deltaLength = bits->read(17);
    } else if (mode->type == 2) {
        mode->exeMode = bits->read(8);
    }
    return mode->type <= 7;
}

void appendDictionary(std::vector<std::uint8_t>* dictionary, std::uint8_t value,
                      std::size_t dictionarySize)
{
    dictionary->push_back(value);
    if (dictionary->size() > dictionarySize * 8)
        dictionary->erase(dictionary->begin(), dictionary->end() -
                          static_cast<std::ptrdiff_t>(dictionarySize));
}

bool readLz77Chunk(BitReader* bits, Lz77State* state,
                   std::vector<std::uint8_t>* dictionary,
                   std::size_t dictionarySize, std::size_t requested,
                   bool allowModeChange, std::vector<std::uint8_t>* output,
                   bool* modeChanged, AceMode* nextMode)
{
    if (!bits || !state || !dictionary || !output || !modeChanged || !nextMode)
        return false;
    *modeChanged = false;
    output->clear();
    while (output->size() < requested) {
        if (state->symbolsLeft == 0) {
            state->mainTree = readTree(bits, 11, 284);
            state->lengthTree = readTree(bits, 11, 255);
            state->symbolsLeft = bits->read(15);
            if (!state->symbolsLeft) return false;
        }
        --state->symbolsLeft;
        const unsigned symbol = state->mainTree.symbol(bits);
        if (symbol <= 255) {
            const std::uint8_t value = static_cast<std::uint8_t>(symbol);
            output->push_back(value);
            appendDictionary(dictionary, value, dictionarySize);
            continue;
        }
        if (symbol == 283) {
            if (!allowModeChange) return false;
            nextMode->type = bits->read(8);
            if (nextMode->type == 1) {
                nextMode->deltaDistance = bits->read(8);
                nextMode->deltaLength = bits->read(17);
            } else if (nextMode->type == 2) {
                nextMode->exeMode = bits->read(8);
            } else if (nextMode->type > 7) {
                return false;
            }
            *modeChanged = true;
            return true;
        }
        if (symbol > 282) return false;
        std::uint32_t distance = 0;
        std::uint32_t length = 0;
        if (symbol <= 259) {
            const unsigned slot = symbol & 3U;
            distance = state->distances[3U - slot];
            length = state->lengthTree.symbol(bits) + (slot > 1 ? 3U : 2U);
            for (unsigned i = 3U - slot; i < 3; ++i)
                state->distances[i] = state->distances[i + 1];
            state->distances[3] = distance;
        } else {
            const unsigned width = symbol - 260U;
            distance = bits->knownWidth(width);
            length = state->lengthTree.symbol(bits);
            for (unsigned i = 0; i < 3; ++i)
                state->distances[i] = state->distances[i + 1];
            state->distances[3] = distance;
            length += distance <= 255 ? 2U : (distance <= 8191 ? 3U : 4U);
        }
        ++distance;
        if (distance > dictionarySize || distance > dictionary->size() ||
            length > requested - output->size()) return false;
        for (std::uint32_t i = 0; i < length; ++i) {
            const std::uint8_t value = (*dictionary)[dictionary->size() - distance];
            output->push_back(value);
            appendDictionary(dictionary, value, dictionarySize);
        }
    }
    return true;
}

bool decodeLz77(const std::vector<std::uint8_t>& packed, std::uint64_t outputSize,
                unsigned dictionaryBits, std::vector<std::uint8_t>* dictionary,
                std::vector<std::uint8_t>* output)
{
    if (!dictionary || !output || dictionaryBits < 10 || dictionaryBits > 22 ||
        outputSize > output->max_size()) return false;
    const std::size_t dictionarySize = std::size_t(1) << dictionaryBits;
    if (dictionary->size() > dictionarySize)
        dictionary->erase(dictionary->begin(), dictionary->end() -
                          static_cast<std::ptrdiff_t>(dictionarySize));
    BitReader bits(packed);
    Lz77State state;
    output->clear();
    output->reserve(static_cast<std::size_t>(outputSize));
    while (output->size() < outputSize) {
        std::vector<std::uint8_t> chunk;
        bool changed = false;
        AceMode nextMode;
        const std::size_t remaining = static_cast<std::size_t>(outputSize) - output->size();
        if (!readLz77Chunk(&bits, &state, dictionary, dictionarySize, remaining,
                           false, &chunk, &changed, &nextMode) || changed || chunk.empty())
            return false;
        output->insert(output->end(), chunk.begin(), chunk.end());
    }
    return true;
}

void appendOutput(std::vector<std::uint8_t>* output,
                  const std::vector<std::uint8_t>& bytes)
{
    output->insert(output->end(), bytes.begin(), bytes.end());
}

bool applyExeFilter(const std::vector<std::uint8_t>& input, std::uint64_t baseOffset,
                    unsigned exeMode, std::vector<std::uint8_t>* pending,
                    std::vector<std::uint8_t>* output, bool flush)
{
    std::vector<std::uint8_t> data;
    data.reserve(pending->size() + input.size());
    data.insert(data.end(), pending->begin(), pending->end());
    data.insert(data.end(), input.begin(), input.end());
    const std::uint64_t startOffset = baseOffset;
    pending->clear();
    std::size_t i = 0;
    while (i < data.size()) {
        const std::uint8_t opcode = data[i];
        if (opcode != 0xE8 && opcode != 0xE9) {
            output->push_back(opcode);
            ++i;
            continue;
        }
        const bool rel32 = opcode == 0xE8 && exeMode != 0;
        const std::size_t width = rel32 ? 4 : 2;
        if (data.size() - i - 1 < width) {
            if (!flush) pending->assign(data.begin() + i, data.end());
            else output->insert(output->end(), data.begin() + i, data.end());
            break;
        }
        std::uint32_t value = std::uint32_t(data[i + 1]) |
            (std::uint32_t(data[i + 2]) << 8);
        if (rel32) value |= (std::uint32_t(data[i + 3]) << 16) |
                           (std::uint32_t(data[i + 4]) << 24);
        value -= static_cast<std::uint32_t>(startOffset + i);
        output->push_back(opcode);
        output->push_back(std::uint8_t(value));
        output->push_back(std::uint8_t(value >> 8));
        if (rel32) {
            output->push_back(std::uint8_t(value >> 16));
            output->push_back(std::uint8_t(value >> 24));
        }
        i += width + 1;
    }
    return true;
}

unsigned aceBitWidth(unsigned value)
{
    unsigned width = 0;
    while (value) {
        ++width;
        value >>= 1;
    }
    return width;
}

std::int32_t signedByte(std::uint8_t value)
{
    return value < 128 ? value : std::int32_t(value) - 256;
}

std::uint8_t byteValue(std::int32_t value)
{
    return static_cast<std::uint8_t>(value & 0xFF);
}

std::uint32_t rotateLeft(std::uint32_t value, unsigned count)
{
    return (value << count) | (value >> (32 - count));
}

std::array<std::uint32_t, 5> deriveAceKey(const QByteArray& password)
{
    const QByteArray truncated = password.left(50);
    std::uint8_t block[60] = {};
    if (!truncated.isEmpty())
        std::memcpy(block, truncated.constData(), static_cast<std::size_t>(truncated.size()));
    block[truncated.size()] = 0x80;

    std::uint32_t words[80] = {};
    for (unsigned i = 0; i < 15; ++i) words[i] = read32(block + i * 4);
    words[15] = static_cast<std::uint32_t>(truncated.size()) * 8U;
    for (unsigned i = 16; i < 80; ++i)
        words[i] = words[i - 16] ^ words[i - 14] ^ words[i - 8] ^ words[i - 3];

    const std::uint32_t initial[5] = {
        0x67452301U, 0xEFCDAB89U, 0x98BADCFEU, 0x10325476U, 0xC3D2E1F0U
    };
    std::uint32_t a = initial[0], b = initial[1], c = initial[2];
    std::uint32_t d = initial[3], e = initial[4];
    for (unsigned i = 0; i < 80; ++i) {
        std::uint32_t function = 0;
        std::uint32_t constant = 0;
        if (i < 20) {
            function = (b & c) | (~b & d);
            constant = 0x5A827999U;
        } else if (i < 40) {
            function = b ^ c ^ d;
            constant = 0x6ED9EBA1U;
        } else if (i < 60) {
            function = (b & c) | (b & d) | (c & d);
            constant = 0x8F1BBCDCU;
        } else {
            function = b ^ c ^ d;
            constant = 0xCA62C1D6U;
        }
        const std::uint32_t next = rotateLeft(a, 5) + function + e + words[i] + constant;
        e = d;
        d = c;
        c = rotateLeft(b, 30);
        b = a;
        a = next;
    }
    return {{a + initial[0], b + initial[1], c + initial[2],
             d + initial[3], e + initial[4]}};
}

class AceBlowfish {
public:
    explicit AceBlowfish(const QByteArray& password)
    {
        const std::array<std::uint32_t, 5> key = deriveAceKey(password);
        for (unsigned i = 0; i < 18; ++i)
            p_[i] = ace::kBlowfishInitialState[i] ^ key[i % key.size()];
        std::copy(ace::kBlowfishInitialState + 18,
                  ace::kBlowfishInitialState + 18 + 4 * 256, s_);
        std::uint32_t left = 0, right = 0;
        for (unsigned i = 0; i < 18; i += 2) {
            encryptBlock(&left, &right);
            p_[i] = left;
            p_[i + 1] = right;
        }
        for (unsigned box = 0; box < 4; ++box) {
            for (unsigned i = 0; i < 256; i += 2) {
                encryptBlock(&left, &right);
                s_[box * 256 + i] = left;
                s_[box * 256 + i + 1] = right;
            }
        }
    }

    bool decryptCbc(std::vector<std::uint8_t>* data) const
    {
        if (!data || data->size() % 8) return false;
        std::uint32_t previousLeft = 0, previousRight = 0;
        for (std::size_t offset = 0; offset < data->size(); offset += 8) {
            const std::uint32_t cipherLeft = read32(data->data() + offset);
            const std::uint32_t cipherRight = read32(data->data() + offset + 4);
            std::uint32_t left = cipherLeft, right = cipherRight;
            decryptBlock(&left, &right);
            write32(data->data() + offset, left ^ previousLeft);
            write32(data->data() + offset + 4, right ^ previousRight);
            previousLeft = cipherLeft;
            previousRight = cipherRight;
        }
        return true;
    }

private:
    static void write32(std::uint8_t* output, std::uint32_t value)
    {
        output[0] = static_cast<std::uint8_t>(value);
        output[1] = static_cast<std::uint8_t>(value >> 8);
        output[2] = static_cast<std::uint8_t>(value >> 16);
        output[3] = static_cast<std::uint8_t>(value >> 24);
    }

    std::uint32_t round(std::uint32_t value) const
    {
        const unsigned a = value >> 24;
        const unsigned b = (value >> 16) & 0xFFU;
        const unsigned c = (value >> 8) & 0xFFU;
        const unsigned d = value & 0xFFU;
        return ((s_[a] + s_[256 + b]) ^ s_[512 + c]) + s_[768 + d];
    }

    void encryptBlock(std::uint32_t* left, std::uint32_t* right) const
    {
        for (unsigned i = 0; i < 16; i += 2) {
            *left ^= p_[i];
            *right ^= round(*left) ^ p_[i + 1];
            *left ^= round(*right);
        }
        *left ^= p_[16];
        *right ^= p_[17];
        std::swap(*left, *right);
    }

    void decryptBlock(std::uint32_t* left, std::uint32_t* right) const
    {
        for (int i = 16; i > 0; i -= 2) {
            *left ^= p_[i + 1];
            *right ^= round(*left) ^ p_[i];
            *left ^= round(*right);
        }
        *left ^= p_[1];
        *right ^= p_[0];
        std::swap(*left, *right);
    }

    std::uint32_t p_[18] = {};
    std::uint32_t s_[4 * 256] = {};
};

bool decryptAcePayload(std::vector<std::uint8_t>* packed, const QString& password)
{
    if (!packed) return false;
    const AceBlowfish cipher(password.toUtf8());
    return cipher.decryptCbc(packed);
}

bool readStoreRange(const fs::ByteStorePtr& file, std::uint64_t offset,
                    std::size_t length, std::vector<std::uint8_t>* output)
{
    if (!file || !output || file->capacity() < 0 ||
        offset > std::uint64_t(file->capacity()) ||
        length > std::uint64_t(file->capacity()) - offset ||
        length > output->max_size()) return false;
    output->resize(length);
    std::size_t done = 0;
    while (done < length) {
        const int request = static_cast<int>(std::min<std::size_t>(
            length - done, 4 * 1024 * 1024));
        const int read = file->read(static_cast<std::int64_t>(offset + done),
                                    output->data() + done, request);
        if (read != request) return false;
        done += static_cast<std::size_t>(read);
    }
    return true;
}

class SoundDecoder {
    struct SymbolReader {
        std::vector<HuffmanTree> trees;
        std::uint32_t symbolsLeft = 0;

        void initialize(BitReader* bits, unsigned count)
        {
            trees.resize(count);
            for (HuffmanTree& tree : trees) tree = readTree(bits, 10, 289);
            symbolsLeft = bits->read(15);
            if (!symbolsLeft) throw std::runtime_error("empty ACE SOUND symbol block");
        }

        unsigned read(BitReader* bits, unsigned model)
        {
            if (!symbolsLeft) initialize(bits, static_cast<unsigned>(trees.size()));
            if (model >= trees.size()) throw std::runtime_error("invalid ACE SOUND model");
            --symbolsLeft;
            return trees[model].symbol(bits);
        }
    };

    struct Channel {
        SymbolReader* symbols = nullptr;
        unsigned modelBase = 0;
        std::int32_t predictorCounts[2] = {0, 0};
        std::int32_t previousPredictorCounts[2] = {0, 0};
        std::int32_t differences[4] = {0, 0, 0, 0};
        std::int32_t coefficients[4] = {0, 0, 0, 0};
        std::int32_t errorSums[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};
        std::uint32_t byteCount = 0;
        std::int32_t lastSample = 0;
        std::int32_t lastDelta = 0;
        std::int32_t adaptiveCount = 0;
        unsigned adaptiveModel = 0;
        unsigned getState = 0;
        unsigned getCode = 0;

        unsigned symbol(BitReader* bits)
        {
            unsigned model = getState << 1;
            if (!model) model += adaptiveModel;
            return symbols->read(bits, model + modelBase);
        }

        bool value(BitReader* bits, std::int32_t* output, bool* modeChanged,
                   AceMode* nextMode)
        {
            *modeChanged = false;
            unsigned raw = 0;
            if (getState != 2) {
                getCode = symbol(bits);
                if (getCode == 288) {
                    *modeChanged = true;
                    return readMode(bits, nextMode);
                }
            }
            if (getState == 0) {
                if (getCode >= 32) {
                    raw = getCode - 32;
                    adaptiveCount = (adaptiveCount * 7 >> 3) + static_cast<std::int32_t>(raw);
                    adaptiveModel = adaptiveCount > 40 ? 1U : 0U;
                } else {
                    getState = 2;
                }
            } else if (getState == 1) {
                raw = getCode;
                getState = 0;
            }
            if (getState == 2) {
                if (getCode == 0) getState = 1;
                else --getCode;
                raw = 0;
            }
            *output = (raw & 1U) ? -static_cast<std::int32_t>(raw >> 1) - 1
                                  : static_cast<std::int32_t>(raw >> 1);
            return true;
        }

        std::int32_t predict() const
        {
            return predictorCounts[0] > predictorCounts[1]
                ? lastSample : predictedSample();
        }

        std::int32_t predictedSample() const
        {
            return (8 * lastSample + coefficients[0] * differences[0] +
                    coefficients[1] * differences[1] + coefficients[2] * differences[2] +
                    coefficients[3] * differences[3]) >> 3;
        }

        void adjust(std::int32_t sample)
        {
            ++byteCount;
            const std::int32_t prediction = predictedSample();
            const std::int32_t error = signedByte(byteValue(prediction - sample)) << 3;
            for (unsigned i = 0; i < 4; ++i) {
                const std::int32_t candidate = differences[i];
                errorSums[2 * i] += std::abs(error - candidate);
                errorSums[2 * i + 1] += std::abs(error + candidate);
            }
            errorSums[8] += std::abs(error);
            lastDelta = signedByte(byteValue(sample - lastSample));
            predictorCounts[0] += static_cast<std::int32_t>(aceBitWidth(
                static_cast<unsigned>(std::abs(signedByte(byteValue(error >> 3))))));
            predictorCounts[1] += static_cast<std::int32_t>(aceBitWidth(
                static_cast<unsigned>(std::abs(signedByte(byteValue(lastSample - sample))))));
            lastSample = sample;
            if ((byteCount & 31U) == 0) {
                std::int32_t minimum = 0xFFFF;
                unsigned best = 8;
                for (int i = 8; i >= 0; --i) {
                    if (errorSums[i] <= minimum) {
                        minimum = errorSums[i];
                        best = static_cast<unsigned>(i);
                    }
                    errorSums[i] = 0;
                }
                if (best != 8) {
                    const unsigned coefficient = best >> 1;
                    if ((best & 1U) == 0) {
                        if (coefficients[coefficient] >= -16) --coefficients[coefficient];
                    } else if (coefficients[coefficient] <= 16) {
                        ++coefficients[coefficient];
                    }
                }
                if ((byteCount & 255U) == 0) {
                    for (unsigned i = 0; i < 2; ++i) {
                        predictorCounts[i] -= previousPredictorCounts[i];
                        previousPredictorCounts[i] = predictorCounts[i];
                    }
                }
            }
            differences[3] = differences[2];
            differences[2] = differences[1];
            differences[1] = lastDelta - differences[0];
            differences[0] = lastDelta;
        }
    };

public:
    bool initialize(unsigned mode)
    {
        if (mode < 3 || mode > 6) return false;
        mode_ = mode - 3;
        static const unsigned channelCounts[] = {1, 2, 3, 3};
        channels_.assign(channelCounts[mode_], Channel());
        symbols_.trees.clear();
        symbols_.trees.resize(channels_.size() * 3);
        symbols_.symbolsLeft = 0;
        for (std::size_t i = 0; i < channels_.size(); ++i) {
            channels_[i].symbols = &symbols_;
            channels_[i].modelBase = static_cast<unsigned>(3 * i);
        }
        return true;
    }

    bool read(BitReader* bits, std::size_t requested, std::vector<std::uint8_t>* output,
              bool* modeChanged, AceMode* nextMode)
    {
        if (!bits || !output || !modeChanged || !nextMode || channels_.empty()) return false;
        output->clear();
        *modeChanged = false;
        const std::size_t count = requested & ~std::size_t(3);
        static const unsigned channelMap[4][4] = {
            {0, 0, 0, 0}, {0, 1, 0, 1}, {0, 1, 0, 2}, {1, 0, 2, 0}
        };
        for (std::size_t i = 0; i < count; ++i) {
            std::int32_t delta = 0;
            Channel& channel = channels_[channelMap[mode_][i & 3U]];
            if (!channel.value(bits, &delta, modeChanged, nextMode)) return false;
            if (*modeChanged) return true;
            const std::int32_t sample = signedByte(byteValue(channel.predict() + delta));
            output->push_back(byteValue(sample));
            channel.adjust(sample);
        }
        return true;
    }

private:
    unsigned mode_ = 0;
    SymbolReader symbols_;
    std::vector<Channel> channels_;
};

class PicDecoder {
    struct ErrorContext {
        unsigned used = 0;
        unsigned predictor = 0;
        unsigned average = 4;
        unsigned errors[4] = {0, 0, 0, 0};
    };

    struct PixelDecoder {
        std::uint8_t a = 0, b = 0, c = 0, d = 0, x = 0;
        unsigned kind = 0;

        void shift() { c = a; a = d; b = x; }
        unsigned context() const
        {
            const int dA = quantize(int(d) - int(a));
            const int aC = quantize(int(a) - int(c));
            const int cB = quantize(int(c) - int(b));
            return static_cast<unsigned>(std::abs(81 * dA + 9 * aC + cB));
        }
        static int quantize(int difference)
        {
            const int magnitude = std::abs(difference);
            int value = magnitude == 0 ? 0 : magnitude < 3 ? 1 :
                        magnitude < 7 ? 2 : magnitude < 21 ? 3 : 4;
            return difference < 0 ? -value : value;
        }
        unsigned predict(unsigned choice) const
        {
            if (choice == 0) return a;
            if (choice == 1) return b;
            if (choice == 2) return (unsigned(a) + b) >> 1;
            return byteValue(int(a) + int(b) - int(c));
        }
        void updateD(std::uint8_t thisD, std::uint8_t refD)
        {
            if (kind == 0) d = thisD;
            else if (kind == 1) d = byteValue(128 + int(thisD) - int(refD));
            else d = byteValue(128 + int(thisD) - (int(refD) * 11 >> 4));
        }
        std::uint8_t produce(std::uint8_t ref) const
        {
            if (kind == 0) return x;
            if (kind == 1) return byteValue(int(x) + int(ref) - 128);
            return byteValue(int(x) + (int(ref) * 11 >> 4) - 128);
        }
        bool updateX(BitReader* bits, ErrorContext* context)
        {
            ++context->used;
            const unsigned r = context->average / context->used;
            const int epsilon = bits->rice(aceBitWidth(r), true);
            x = byteValue(int(predict(context->predictor)) + epsilon);
            context->average += static_cast<unsigned>(std::abs(epsilon));
            if (context->used == 128) {
                context->used >>= 1;
                context->average >>= 1;
            }
            unsigned best = 0;
            for (unsigned i = 0; i < 4; ++i) {
                const int difference = signedByte(byteValue(int(x) - int(predict(i))));
                const unsigned width = difference >= 0
                    ? aceBitWidth(static_cast<unsigned>(2 * difference))
                    : aceBitWidth(static_cast<unsigned>(-2 * difference - 1));
                context->errors[i] += width;
                if (i && context->errors[i] < context->errors[best]) best = i;
            }
            context->predictor = best;
            if (context->errors[0] > 127 || context->errors[1] > 127 ||
                context->errors[2] > 127 || context->errors[3] > 127)
                for (unsigned i = 0; i < 4; ++i) context->errors[i] >>= 1;
            return true;
        }
    };

public:
    bool initialize(BitReader* bits)
    {
        if (!bits) return false;
        width_ = static_cast<unsigned>(bits->rice(12, false));
        planes_ = static_cast<unsigned>(bits->rice(2, false));
        if (!width_ || width_ > (1U << 20) || !planes_ || planes_ > 32) return false;
        previousRow_.assign(std::size_t(width_) + planes_, 0);
        modelPlane0_.assign(365, ErrorContext());
        modelOtherPlanes_.assign(365, ErrorContext());
        leftovers_.clear();
        return true;
    }

    bool read(BitReader* bits, std::size_t requested, std::vector<std::uint8_t>* output,
              bool* modeChanged, AceMode* nextMode)
    {
        if (!bits || !output || !modeChanged || !nextMode || !width_) return false;
        output->clear();
        *modeChanged = false;
        if (!leftovers_.empty()) {
            const std::size_t count = std::min(requested, leftovers_.size());
            output->insert(output->end(), leftovers_.begin(), leftovers_.begin() + count);
            leftovers_.erase(leftovers_.begin(), leftovers_.begin() + count);
        }
        while (output->size() < requested) {
            if (!bits->read(1)) {
                *modeChanged = true;
                return readMode(bits, nextMode);
            }
            std::vector<std::uint8_t> row(std::size_t(width_) + planes_, 0);
            for (unsigned plane = 0; plane < planes_; ++plane) {
                PixelDecoder decoder;
                if (plane != 0) {
                    decoder.kind = bits->read(2);
                    if (decoder.kind > 2) return false;
                    decoder.a = decoder.b = decoder.c = decoder.x = 128;
                }
                std::vector<ErrorContext>& model = plane == 0 ? modelPlane0_ : modelOtherPlanes_;
                const std::size_t aboveLeft = plane == 0 ? previousRow_.size() - 1 : plane - 1;
                decoder.updateD(previousRow_[plane], previousRow_[aboveLeft]);
                for (unsigned col = plane; col < width_; col += planes_) {
                    decoder.shift();
                    const std::size_t diagonal = col + planes_ - 1;
                    decoder.updateD(previousRow_[col + planes_], previousRow_[diagonal]);
                    const unsigned context = decoder.context();
                    if (context >= model.size() || !decoder.updateX(bits, &model[context])) return false;
                    const std::size_t left = col == 0 ? row.size() - 1 : col - 1;
                    row[col] = decoder.produce(row[left]);
                }
            }
            previousRow_ = row;
            const std::size_t count = std::min<std::size_t>(requested - output->size(), width_);
            output->insert(output->end(), row.begin(), row.begin() + count);
            if (count < width_) leftovers_.assign(row.begin() + count, row.begin() + width_);
        }
        return true;
    }

private:
    unsigned width_ = 0;
    unsigned planes_ = 0;
    std::vector<std::uint8_t> previousRow_;
    std::vector<ErrorContext> modelPlane0_;
    std::vector<ErrorContext> modelOtherPlanes_;
    std::vector<std::uint8_t> leftovers_;
};

bool decodeBlocked(const std::vector<std::uint8_t>& packed, std::uint64_t outputSize,
                   unsigned dictionaryBits, std::vector<std::uint8_t>* dictionary,
                   std::vector<std::uint8_t>* output)
{
    if (!dictionary || !output || dictionaryBits < 10 || dictionaryBits > 22 ||
        outputSize > output->max_size()) return false;
    const std::size_t dictionarySize = std::size_t(1) << dictionaryBits;
    if (dictionary->size() > dictionarySize)
        dictionary->erase(dictionary->begin(), dictionary->end() -
                          static_cast<std::ptrdiff_t>(dictionarySize));
    BitReader bits(packed);
    Lz77State state;
    AceMode mode;
    AceMode pendingMode;
    bool hasPendingMode = false;
    std::uint32_t lastDelta = 0;
    std::vector<std::uint8_t> pendingExe;
    SoundDecoder sound;
    PicDecoder pic;
    output->clear();
    output->reserve(static_cast<std::size_t>(outputSize));
    while (output->size() + pendingExe.size() < outputSize) {
        if (hasPendingMode) {
            if (mode.type != pendingMode.type) {
                if (pendingMode.type >= 3 && pendingMode.type <= 6 &&
                    !sound.initialize(pendingMode.type)) return false;
                if (pendingMode.type == 7 && !pic.initialize(&bits)) return false;
            }
            mode = pendingMode;
            hasPendingMode = false;
        }
        std::vector<std::uint8_t> chunk;
        bool changed = false;
        AceMode nextMode;
        if (mode.type == 1) {
            if (!mode.deltaDistance || !mode.deltaLength ||
                mode.deltaLength > outputSize - output->size() - pendingExe.size())
                return false;
            const std::size_t deltaLength = mode.deltaLength;
            std::vector<std::uint8_t> delta;
            delta.reserve(deltaLength);
            while (delta.size() < deltaLength) {
                const std::size_t need = deltaLength - delta.size();
                if (!readLz77Chunk(&bits, &state, dictionary, dictionarySize, need,
                                   true, &chunk, &changed, &nextMode)) return false;
                delta.insert(delta.end(), chunk.begin(), chunk.end());
                if (changed) {
                    if (hasPendingMode) return false;
                    pendingMode = nextMode;
                    hasPendingMode = true;
                }
                if (delta.empty() && hasPendingMode) break;
                if (chunk.empty() && !changed) return false;
            }
            if (delta.empty() && hasPendingMode) continue;
            if (delta.size() != deltaLength || deltaLength % mode.deltaDistance != 0)
                return false;
            for (std::uint8_t& value : delta) {
                value = std::uint8_t(value + lastDelta);
                lastDelta = value;
            }
            const std::size_t planeSize = deltaLength / mode.deltaDistance;
            for (std::size_t pos = 0; pos < planeSize; ++pos)
                for (unsigned plane = 0; plane < mode.deltaDistance; ++plane)
                    output->push_back(delta[std::size_t(plane) * planeSize + pos]);
        } else if (mode.type <= 2) {
            const std::size_t remaining = static_cast<std::size_t>(
                outputSize - output->size() - pendingExe.size());
            if (!readLz77Chunk(&bits, &state, dictionary, dictionarySize, remaining,
                               true, &chunk, &changed, &nextMode)) {
                return false;
            }
            if (mode.type == 2)
                applyExeFilter(chunk, output->size(), mode.exeMode, &pendingExe, output,
                               changed || output->size() + pendingExe.size() +
                                          chunk.size() == outputSize);
            else
                appendOutput(output, chunk);
        } else if (mode.type <= 6) {
            const std::size_t remaining = static_cast<std::size_t>(
                outputSize - output->size() - pendingExe.size());
            if (!sound.read(&bits, remaining, &chunk, &changed, &nextMode)) return false;
            dictionary->insert(dictionary->end(), chunk.begin(), chunk.end());
            if (dictionary->size() > dictionarySize)
                dictionary->erase(dictionary->begin(), dictionary->end() -
                                  static_cast<std::ptrdiff_t>(dictionarySize));
            appendOutput(output, chunk);
        } else if (mode.type == 7) {
            const std::size_t remaining = static_cast<std::size_t>(
                outputSize - output->size() - pendingExe.size());
            if (!pic.read(&bits, remaining, &chunk, &changed, &nextMode)) return false;
            dictionary->insert(dictionary->end(), chunk.begin(), chunk.end());
            if (dictionary->size() > dictionarySize)
                dictionary->erase(dictionary->begin(), dictionary->end() -
                                  static_cast<std::ptrdiff_t>(dictionarySize));
            appendOutput(output, chunk);
        } else {
            return false;
        }
        if (changed) {
            if (mode.type == 2 && (nextMode.type != 2 || nextMode.exeMode != mode.exeMode))
                applyExeFilter({}, output->size(), mode.exeMode, &pendingExe, output, true);
            pendingMode = nextMode;
            hasPendingMode = true;
        }
        if (chunk.empty() && !changed) return false;
    }
    if (mode.type == 2 && !pendingExe.empty())
        applyExeFilter({}, output->size(), mode.exeMode, &pendingExe, output, true);
    return output->size() == outputSize;
}

bool decodeMember(const AceEntry& entry,
                  std::vector<std::uint8_t>* dictionary,
                  std::vector<std::uint8_t>* output, const QString& password)
{
    if (!dictionary || !output || entry.packedSize > std::numeric_limits<std::size_t>::max() ||
        entry.unpackedSize > std::numeric_limits<std::size_t>::max() ||
        entry.packedSize > output->max_size() ||
        entry.unpackedSize > output->max_size()) return false;
    std::vector<std::uint8_t> packed;
    packed.reserve(static_cast<std::size_t>(entry.packedSize));
    for (const AceSegment& segment : entry.segments) {
        if (!segment.file || segment.packedSize > entry.packedSize - packed.size() ||
            segment.packedSize > std::numeric_limits<std::size_t>::max()) return false;
        std::vector<std::uint8_t> part;
        if (!readStoreRange(segment.file, segment.dataOffset,
                            static_cast<std::size_t>(segment.packedSize), &part)) return false;
        packed.insert(packed.end(), part.begin(), part.end());
    }
    if (packed.size() != entry.packedSize) return false;
    if (entry.encrypted && !decryptAcePayload(&packed, password)) return false;
    output->clear();
    if (entry.packedSize == 0 && entry.unpackedSize == 0)
        return compression::crc32(output->data(), output->size()) == ~entry.crc;
    if (entry.method == 0) {
        if ((!entry.encrypted && entry.packedSize != entry.unpackedSize) ||
            (entry.encrypted && (entry.packedSize < entry.unpackedSize ||
                                 entry.packedSize - entry.unpackedSize >= 8)))
            return false;
        output->assign(packed.begin(), packed.begin() +
                       static_cast<std::ptrdiff_t>(entry.unpackedSize));
        dictionary->insert(dictionary->end(), output->begin(), output->end());
        const std::size_t dictionarySize = std::size_t(1) <<
            std::min<unsigned>(22, unsigned(entry.params & 15U) + 10U);
        if (dictionary->size() > dictionarySize)
            dictionary->erase(dictionary->begin(), dictionary->end() -
                              static_cast<std::ptrdiff_t>(dictionarySize));
    } else if (entry.method == 1) {
        if (!decodeLz77(packed, entry.unpackedSize,
                        std::min<unsigned>(22, unsigned(entry.params & 15U) + 10U),
                        dictionary, output))
            return false;
    } else if (entry.method == 2) {
        if (!decodeBlocked(packed, entry.unpackedSize,
                           std::min<unsigned>(22, unsigned(entry.params & 15U) + 10U),
                           dictionary, output))
            return false;
    } else {
        return false;
    }
    return output->size() == entry.unpackedSize &&
           compression::crc32(output->data(), output->size()) == ~entry.crc;
}

class AceArchiveReader {
public:
    AceArchiveReader(std::vector<AceEntry> entries, bool solid,
                     QString password)
        : entries_(std::move(entries)), solid_(solid), password_(std::move(password)) {}

    bool decode(std::size_t target, std::vector<std::uint8_t>* output) const
    {
        if (!output || target >= entries_.size()) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        if (!solid_) {
            std::vector<std::uint8_t> dictionary;
            std::vector<std::uint8_t> decoded;
            if (!decodeMember(entries_[target], &dictionary, &decoded, password_)) return false;
            *output = std::move(decoded);
            return true;
        }
        if (target < nextIndex_) {
            dictionary_.clear();
            nextIndex_ = 0;
        }
        for (std::size_t i = nextIndex_; i <= target; ++i) {
            std::vector<std::uint8_t> decoded;
            if (!decodeMember(entries_[i], &dictionary_, &decoded, password_)) return false;
            nextIndex_ = i + 1;
            if (i == target) *output = std::move(decoded);
        }
        return true;
    }

private:
    std::vector<AceEntry> entries_;
    bool solid_;
    QString password_;
    mutable std::mutex mutex_;
    mutable std::vector<std::uint8_t> dictionary_;
    mutable std::size_t nextIndex_ = 0;
};

class AceMemberStore final : public fs::IByteStore {
public:
    AceMemberStore(std::shared_ptr<AceArchiveReader> archive, AceEntry entry,
                   std::size_t index)
        : archive_(std::move(archive)), entry_(std::move(entry)), index_(index) {}

    std::int64_t capacity() const override { return static_cast<std::int64_t>(entry_.unpackedSize); }
    bool cheapRandomAccess() const override { return false; }
    int read(std::int64_t offset, std::uint8_t* destination, int count) const override
    {
        if (offset < 0 || count <= 0 || !destination || offset >= capacity() || !validate()) return 0;
        const std::size_t start = static_cast<std::size_t>(offset);
        const std::size_t amount = std::min<std::size_t>(data_.size() - start,
                                                         static_cast<std::size_t>(count));
        std::memcpy(destination, data_.data() + start, amount);
        return static_cast<int>(amount);
    }
    bool validate() const override
    {
        std::call_once(loadOnce_, [this] {
            try { valid_ = archive_->decode(index_, &data_); }
            catch (...) { data_.clear(); valid_ = false; }
        });
        return valid_;
    }

private:
    std::shared_ptr<AceArchiveReader> archive_;
    AceEntry entry_;
    std::size_t index_;
    mutable std::once_flag loadOnce_;
    mutable std::vector<std::uint8_t> data_;
    mutable bool valid_ = false;
};

} // namespace

ModulePtr AceModule::open(const QString& filePath, const QString& password)
{
    return open(storeForFile(filePath), filePath, password);
}

ModulePtr AceModule::open(const QByteArray& data, const QString& logicalName,
                          const QString& password)
{
    return open(std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()),
        static_cast<std::size_t>(data.size())), logicalName, password);
}

ModulePtr AceModule::open(const fs::ByteStorePtr& file, const QString& sourceName,
                          const QString& password)
{
    auto module = peare::makeUnique<AceModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::ACE;
    module->info_.description = QStringLiteral("ACE archive");
    std::vector<AceEntry> entries;
    bool ace20 = false;
    bool solid = false;
    bool multivolume = false;
    unsigned volumeNumber = 0;
    const std::uint64_t headerOffset = findMainHeader(file);
    if (!file || headerOffset == std::numeric_limits<std::uint64_t>::max() ||
        !parseArchive(file, headerOffset, &entries, &ace20, &solid, &multivolume,
                      &volumeNumber)) {
        module->info_.error = QStringLiteral("Invalid or damaged ACE archive");
        return ModulePtr(std::move(module));
    }
    module->info_.headerOffset = headerOffset;
    if (solid && multivolume && volumeNumber != 0) {
        module->info_.error = QStringLiteral("Solid ACE archives require the first volume");
        return ModulePtr(std::move(module));
    }
    std::vector<std::vector<AceEntry>> volumes;
    volumes.push_back(std::move(entries));
    unsigned loadedVolume = volumeNumber;
    QString volumePath = sourceName;
    const bool canFollowVolumes = QFileInfo(sourceName).isAbsolute() &&
                                  QFileInfo(sourceName).isFile();
    while (multivolume && canFollowVolumes && loadedVolume < 255) {
        const QString nextPath = nextVolumePath(volumePath, loadedVolume);
        if (nextPath.isEmpty()) break;
        const fs::ByteStorePtr nextStore = storeForFile(nextPath);
        const std::uint64_t nextHeader = findMainHeader(nextStore);
        std::vector<AceEntry> nextEntries;
        bool nextAce20 = false;
        bool nextSolid = false;
        bool nextMultivolume = false;
        unsigned nextVolume = 0;
        if (!nextStore || nextHeader == std::numeric_limits<std::uint64_t>::max() ||
            !parseArchive(nextStore, nextHeader, &nextEntries, &nextAce20, &nextSolid,
                          &nextMultivolume, &nextVolume) || !nextMultivolume ||
            nextVolume != loadedVolume + 1 || nextAce20 != ace20 || nextSolid != solid) {
            module->info_.error = QStringLiteral("Invalid ACE volume sequence");
            return ModulePtr(std::move(module));
        }
        volumes.push_back(std::move(nextEntries));
        loadedVolume = nextVolume;
        volumePath = nextPath;
    }
    std::vector<AceEntry> mergedEntries;
    if (!mergeVolumeEntries(volumes, volumeNumber != 0, &mergedEntries)) {
        module->info_.error = QStringLiteral("Invalid ACE member continuation sequence");
        return ModulePtr(std::move(module));
    }
    entries = std::move(mergedEntries);
    const std::shared_ptr<AceArchiveReader> archive =
        std::make_shared<AceArchiveReader>(entries, solid, password);
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const AceEntry& item = entries[i];
        ResourceEntry entry;
        entry.type = item.directory ? QStringLiteral("ACE_DIR") : QStringLiteral("ACE_FILE");
        entry.name = item.path.last();
        entry.hierarchyPath = item.path;
        entry.dataSize = item.unpackedSize;
        entry.isDirectory = item.directory;
        entry.isEmbeddedFile = !item.directory;
        entry.format = ModuleFormat::ACE;
        if (!item.directory)
            entry.content = std::make_shared<AceMemberStore>(archive, item, i);
        module->resources_.push_back(std::move(entry));
    }
    module->info_.description = ace20 ? QStringLiteral("ACE 2.0 archive")
                                      : QStringLiteral("ACE 1.x archive");
    return ModulePtr(std::move(module));
}

} // namespace peare

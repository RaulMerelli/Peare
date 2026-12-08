#include "EggModule.h"
#include "Compat.h"
#include "../compression/Crc32.h"
#include "../compression/LzmaDecoder.h"
#include "../compression/peare/Bzip2Decoder.h"
#include "../fs/QFileByteStore.h"
#include "../fs/DiscStore.h"
#include "../../common/compression/DeflateDecoder.h"
#include "../../common/compression/AesInitialization.h"
#include "../compression/third_party/lzma/Aes.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QMessageAuthenticationCode>
#include <QTextCodec>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <vector>

namespace peare {
namespace {

const std::uint32_t kEgg = UINT32_C(0x41474745);
const std::uint32_t kSplitInfo = UINT32_C(0x24f5a262);
const std::uint32_t kSolidInfo = UINT32_C(0x24e5a060);
const std::uint32_t kFileHeader = UINT32_C(0x0a8590e3);
const std::uint32_t kFilename = UINT32_C(0x0a8591ac);
const std::uint32_t kComment = UINT32_C(0x04c63672);
const std::uint32_t kWindowsInfo = UINT32_C(0x2c86950b);
const std::uint32_t kPosixInfo = UINT32_C(0x1ee922e5);
const std::uint32_t kEncryptInfo = UINT32_C(0x08d1470f);
const std::uint32_t kBlockHeader = UINT32_C(0x02b50c13);
const std::uint32_t kDummy = UINT32_C(0x07463307);
const std::uint32_t kSkip = UINT32_C(0xffff0000);
const std::uint32_t kGlobalEncrypt = UINT32_C(0x08d144a8);
const std::uint32_t kEnd = UINT32_C(0x08e28222);
const std::size_t kMaxEntries = 1000000;
const std::uint64_t kMaxExpandedMember = UINT64_C(0x40000000);

std::uint16_t u16(const std::uint8_t* p)
{
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t u32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t u64(const std::uint8_t* p)
{
    return std::uint64_t(u32(p)) | (std::uint64_t(u32(p + 4)) << 32);
}

bool readAt(const fs::ByteStorePtr& store, std::uint64_t offset,
            std::uint8_t* out, std::size_t size)
{
    if (!store || (size && !out) || offset > std::uint64_t(store->capacity()) ||
        size > std::uint64_t(store->capacity()) - offset ||
        size > std::size_t(std::numeric_limits<int>::max())) return false;
    return size == 0 || store->readExactlyChecked(
        static_cast<std::int64_t>(offset), out, static_cast<int>(size));
}

bool read32At(const fs::ByteStorePtr& store, std::uint64_t offset, std::uint32_t* value)
{
    std::uint8_t bytes[4];
    if (!value || !readAt(store, offset, bytes, sizeof(bytes))) return false;
    *value = u32(bytes);
    return true;
}

fs::ByteStorePtr fileStore(const QString& path)
{
    auto store = std::make_shared<fs::QFileByteStore>(path);
    return store->validate() ? store : fs::ByteStorePtr();
}

QString decodedText(const std::uint8_t* data, std::size_t size, std::uint8_t flags,
                    std::uint16_t locale)
{
    if (size > std::size_t(std::numeric_limits<int>::max())) return QString();
    const QByteArray bytes(reinterpret_cast<const char*>(data), int(size));
    if (flags & 0x08) {
        const char* codecName = locale == 932 ? "Shift-JIS" :
                                locale == 949 ? "EUC-KR" : nullptr;
        QTextCodec* codec = codecName ? QTextCodec::codecForName(codecName) : nullptr;
        if (codec) return codec->toUnicode(bytes);
        return QString::fromLocal8Bit(bytes);
    }
    QTextCodec* utf8 = QTextCodec::codecForName("UTF-8");
    if (!utf8) return QString::fromLatin1(bytes);
    QTextCodec::ConverterState state;
    const QString text = utf8->toUnicode(bytes.constData(), bytes.size(), &state);
    return state.invalidChars == 0 ? text : QString();
}

QStringList safePath(const QString& input)
{
    QString path = input;
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char(':'))) return {};
    QStringList parts;
    for (const QString& part : path.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (part == QLatin1String(".")) continue;
        if (part == QLatin1String("..")) return {};
        parts.push_back(part);
    }
    return parts;
}

struct EggBlock {
    std::uint8_t method = 0;
    std::uint32_t unpacked = 0;
    std::uint32_t packed = 0;
    std::uint32_t crc = 0;
    std::uint64_t offset = 0;
};

struct EggFile {
    std::uint32_t id = 0;
    QString name;
    QStringList path;
    std::uint64_t unpacked = 0;
    std::uint8_t attributes = 0;
    std::uint16_t locale = 0;
    std::uint8_t nameFlags = 0;
    std::uint32_t parentId = 0;
    bool hasParent = false;
    bool hasEncryption = false;
    bool encryptedName = false;
    std::uint8_t crypto = 0;
    std::vector<std::uint8_t> cryptoInfo;
    std::vector<EggBlock> blocks;
};

bool readExtra(const fs::ByteStorePtr& store, std::uint64_t* pos,
               std::uint8_t* flags, std::uint32_t* size)
{
    std::uint8_t head[5] = {};
    if (!pos || !flags || !size || !readAt(store, *pos, head, 3)) return false;
    *flags = head[0];
    std::size_t width = 3;
    if (*flags & 1) {
        if (!readAt(store, *pos, head, 5)) return false;
        *size = u32(head + 1);
        width = 5;
    } else {
        *size = u16(head + 1);
    }
    if (*size > std::uint64_t(store->capacity()) - (*pos + width)) return false;
    *pos += width;
    return true;
}

bool markerAt(const fs::ByteStorePtr& store, std::uint64_t pos, std::uint32_t marker)
{
    std::uint32_t value = 0;
    return read32At(store, pos, &value) && value == marker;
}

bool readCryptoInfo(const fs::ByteStorePtr& store, std::uint64_t* pos,
                    std::uint32_t declared, EggFile* entry)
{
    if (!declared || !entry) return false;
    std::uint8_t method = 0;
    if (!readAt(store, *pos, &method, 1)) return false;
    ++*pos;
    const std::uint32_t remaining = declared - 1;
    std::vector<std::uint32_t> candidates;
    if (method == 0) candidates = {16};
    else if (method == 1 || method == 5) candidates = {20, 10};
    else if (method == 2 || method == 6) candidates = {28, 18};
    else return false;
    std::uint32_t chosen = remaining;
    if (std::find(candidates.begin(), candidates.end(), remaining) == candidates.end() ||
        !markerAt(store, *pos + remaining, kEnd)) {
        bool found = false;
        for (std::uint32_t candidate : candidates) {
            if (candidate <= std::uint64_t(store->capacity()) - *pos &&
                markerAt(store, *pos + candidate, kEnd)) {
                chosen = candidate;
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    if (chosen > std::uint64_t(store->capacity()) - *pos) return false;
    entry->crypto = method;
    entry->hasEncryption = true;
    entry->cryptoInfo = store->readRange(static_cast<std::int64_t>(*pos), chosen);
    if (entry->cryptoInfo.size() != chosen) return false;
    *pos += chosen;
    return true;
}

bool parseArchive(const fs::ByteStorePtr& store, std::vector<EggFile>* files,
                  bool* isSolid, bool* isEncrypted, QString* error)
{
    if (!store || !files || store->capacity() < 18) return false;
    std::uint8_t header[14];
    if (!readAt(store, 0, header, sizeof(header)) || u32(header) != kEgg) return false;
    std::uint64_t pos = sizeof(header);
    *isSolid = false;
    *isEncrypted = false;

    while (pos + 4 <= std::uint64_t(store->capacity())) {
        std::uint32_t sig = 0;
        if (!read32At(store, pos, &sig)) return false;
        pos += 4;
        if (sig == kEnd) break;
        std::uint8_t flags = 0;
        std::uint32_t size = 0;
        if (sig != kSplitInfo && sig != kSolidInfo && sig != kSkip &&
            sig != kGlobalEncrypt) return false;
        if (!readExtra(store, &pos, &flags, &size)) return false;
        if (sig == kSplitInfo && size < 8) return false;
        if (sig == kSolidInfo) *isSolid = true;
        if (sig == kGlobalEncrypt) *isEncrypted = true;
        pos += size;
    }

    std::map<std::uint32_t, std::size_t> ids;
    while (pos + 4 <= std::uint64_t(store->capacity())) {
        std::uint32_t sig = 0;
        if (!read32At(store, pos, &sig)) return false;
        if (sig == kEnd) {
            pos += 4;
            if (pos == std::uint64_t(store->capacity())) return true;
            if (pos + 4 > std::uint64_t(store->capacity())) return false;
            if (!read32At(store, pos, &sig)) return false;
            if (sig == kEnd) { pos += 4; return pos == std::uint64_t(store->capacity()); }
            if (sig != kFileHeader && sig != kComment && sig != kDummy) return false;
            continue;
        }
        pos += 4;
        if (sig == kComment || sig == kDummy || sig == kGlobalEncrypt) {
            std::uint8_t flags = 0;
            std::uint32_t size = 0;
            if (!readExtra(store, &pos, &flags, &size)) return false;
            pos += size;
            continue;
        }
        if (sig != kFileHeader || files->size() >= kMaxEntries ||
            pos + 12 > std::uint64_t(store->capacity())) return false;
        std::uint8_t fixed[12];
        if (!readAt(store, pos, fixed, sizeof(fixed))) return false;
        EggFile item;
        item.id = u32(fixed);
        item.unpacked = u64(fixed + 4);
        pos += sizeof(fixed);
        if (item.unpacked > kMaxExpandedMember) {
            if (error) *error = QStringLiteral("EGG member exceeds the 1 GiB safety limit");
            return false;
        }
        bool hasName = false;
        for (;;) {
            if (pos + 4 > std::uint64_t(store->capacity())) return false;
            if (!read32At(store, pos, &sig)) return false;
            pos += 4;
            if (sig == kEnd) break;
            std::uint8_t flags = 0;
            std::uint32_t size = 0;
            if (!readExtra(store, &pos, &flags, &size)) return false;
            if (size > std::uint64_t(store->capacity()) - pos) return false;
            if (sig == kFilename) {
                std::uint64_t namePos = pos;
                std::uint32_t remaining = size;
                item.nameFlags = flags;
                if (flags & 0x08) {
                    if (remaining < 2 || !readAt(store, namePos, fixed, 2)) return false;
                    item.locale = u16(fixed);
                    namePos += 2;
                    remaining -= 2;
                }
                if (flags & 0x10) {
                    if (remaining < 4 || !readAt(store, namePos, fixed, 4)) return false;
                    item.parentId = u32(fixed);
                    item.hasParent = true;
                    namePos += 4;
                    remaining -= 4;
                }
                std::vector<std::uint8_t> bytes = store->readRange(
                    static_cast<std::int64_t>(namePos), remaining);
                if (bytes.size() != remaining) return false;
                item.name = decodedText(bytes.data(), bytes.size(), flags, item.locale);
                item.encryptedName = (flags & 0x04) != 0;
                hasName = !item.name.isEmpty();
            } else if (sig == kWindowsInfo) {
                if (size < 9 || !readAt(store, pos + 8, &item.attributes, 1)) return false;
            } else if (sig == kPosixInfo) {
                if (size < 20 || !readAt(store, pos, fixed, 4)) return false;
                if ((u32(fixed) & 0170000U) == 0040000U) item.attributes |= 0x80;
            } else if (sig == kEncryptInfo) {
                if (!readCryptoInfo(store, &pos, size, &item)) return false;
                *isEncrypted = true;
                continue;
            } else if (sig != kComment) {
                if (error) *error = QStringLiteral("Unknown EGG file subheader %1")
                    .arg(sig, 8, 16, QLatin1Char('0'));
                return false;
            }
            pos += size;
        }
        if (!hasName || item.encryptedName) {
            if (error) *error = item.encryptedName
                ? QStringLiteral("Encrypted EGG filenames are not supported")
                : QStringLiteral("EGG file entry has no valid filename");
            return false;
        }
        item.path = safePath(item.name);
        if (item.path.isEmpty()) {
            if (error) *error = QStringLiteral("Unsafe EGG member path");
            return false;
        }
        item.name = item.path.takeLast();
        if (ids.count(item.id)) return false;
        ids[item.id] = files->size();

        std::uint64_t total = 0;
        while (pos + 4 <= std::uint64_t(store->capacity())) {
            if (!read32At(store, pos, &sig)) return false;
            if (sig != kBlockHeader) break;
            pos += 4;
            std::uint8_t blockHeader[14];
            if (!readAt(store, pos, blockHeader, sizeof(blockHeader))) return false;
            EggBlock block;
            block.method = blockHeader[0];
            block.unpacked = u32(blockHeader + 2);
            block.packed = u32(blockHeader + 6);
            block.crc = u32(blockHeader + 10);
            pos += sizeof(blockHeader);
            if (!markerAt(store, pos, kEnd)) return false;
            pos += 4;
            block.offset = pos;
            if (block.packed > std::uint64_t(store->capacity()) - pos ||
                block.unpacked > kMaxExpandedMember - total || block.method > 4) {
                if (error) *error = QStringLiteral("Invalid or unsupported EGG block");
                return false;
            }
            total += block.unpacked;
            pos += block.packed;
            item.blocks.push_back(block);
        }
        if (!*isSolid && total != item.unpacked) {
            if (error) *error = QStringLiteral("EGG member block sizes do not match its header");
            return false;
        }
        files->push_back(std::move(item));
    }
    if (error) *error = QStringLiteral("Truncated EGG archive");
    return false;
}

bool decodeAzo(const std::uint8_t*, std::size_t, std::size_t,
               std::vector<std::uint8_t>*);

class AzoRangeDecoder {
public:
    AzoRangeDecoder(const std::uint8_t* input, std::size_t size)
        : input_(input), size_(size) {}

    bool initialize()
    {
        tag_ = 0;
        for (unsigned i = 0; i < 32; ++i) {
            unsigned bit = 0;
            if (!readBit(&bit)) return false;
            tag_ = (tag_ << 1) | bit;
        }
        return true;
    }

    bool decodeBit(std::uint32_t zeroCount, unsigned totalBits, unsigned* value)
    {
        if (!value || totalBits == 0 || totalBits > 12 ||
            zeroCount == 0 || zeroCount >= (1U << totalBits)) return false;
        const std::uint64_t range = std::uint64_t(up_) - low_ + 1;
        const std::uint64_t unit = std::max<std::uint64_t>(1, range >> totalBits);
        const std::uint64_t scaled = (std::uint64_t(tag_) - low_) / unit;
        if (scaled >= (std::uint64_t(1) << totalBits)) return false;
        if (scaled >= zeroCount) {
            low_ = static_cast<std::uint32_t>(low_ + unit * zeroCount);
            *value = 1;
        } else {
            up_ = static_cast<std::uint32_t>(low_ + unit * zeroCount - 1);
            *value = 0;
        }
        return rescale();
    }

    bool decodeUniform(unsigned bits, std::uint32_t* value)
    {
        if (!value || bits == 0 || bits > 31) return false;
        const std::uint64_t range = std::uint64_t(up_) - low_ + 1;
        const std::uint64_t unit = std::max<std::uint64_t>(1, range >> bits);
        const std::uint64_t scaled = (std::uint64_t(tag_) - low_) / unit;
        if (scaled >= (std::uint64_t(1) << bits)) return false;
        *value = static_cast<std::uint32_t>(scaled);
        up_ = static_cast<std::uint32_t>(low_ + unit * (scaled + 1) - 1);
        low_ = static_cast<std::uint32_t>(low_ + unit * scaled);
        return rescale();
    }

    std::size_t consumed() const { return offset_; }

private:
    bool readBit(unsigned* bit)
    {
        if (!bit) return false;
        if (!bitsLeft_) {
            current_ = offset_ < size_ ? input_[offset_++] : 0;
            bitsLeft_ = 8;
        }
        *bit = (current_ >> (bitsLeft_ - 1)) & 1U;
        --bitsLeft_;
        return true;
    }

    bool rescale()
    {
        while ((low_ & 0x80000000U) == (up_ & 0x80000000U)) {
            unsigned bit = 0;
            if (!readBit(&bit)) return false;
            tag_ = (tag_ << 1) | bit;
            low_ <<= 1;
            up_ = (up_ << 1) | 1U;
        }
        while ((low_ & 0x40000000U) && !(up_ & 0x40000000U)) {
            unsigned bit = 0;
            if (!readBit(&bit)) return false;
            tag_ = ((tag_ << 1) | bit) ^ 0x80000000U;
            low_ = (low_ << 1) & 0x7fffffffU;
            up_ = ((up_ << 1) | 1U | 0x80000000U);
        }
        return true;
    }

    const std::uint8_t* input_;
    std::size_t size_;
    std::size_t offset_ = 0;
    std::uint8_t current_ = 0;
    unsigned bitsLeft_ = 0;
    std::uint32_t low_ = 0;
    std::uint32_t up_ = UINT32_MAX;
    std::uint32_t tag_ = 0;
};

class AzoTreeProbability {
public:
    explicit AzoTreeProbability(unsigned alphabet, unsigned rangeBits = 10)
        : alphabet_(alphabet), bits_(ceilLog2(alphabet)), rangeBits_(rangeBits),
          total_(1U << rangeBits), shift_(rangeBits - 6),
          probabilities_(std::size_t(1) << (bits_ + 1), static_cast<std::uint16_t>(total_ / 2)) {}

    bool decode(AzoRangeDecoder* range, std::uint32_t* value)
    {
        if (!range || !value || !bits_) return false;
        unsigned node = 1;
        std::uint32_t result = 0;
        for (unsigned bitIndex = bits_; bitIndex-- > 0;) {
            unsigned bit = 0;
            std::uint16_t& probability = probabilities_[node];
            if (!range->decodeBit(probability, rangeBits_, &bit)) return false;
            update(probability, bit, total_, shift_);
            result |= std::uint32_t(bit) << bitIndex;
            node = (node << 1) | bit;
        }
        if (result >= alphabet_) return false;
        *value = result;
        return true;
    }

    bool updateValue(std::uint32_t value)
    {
        if (value >= alphabet_) return false;
        unsigned node = 1;
        for (unsigned bitIndex = bits_; bitIndex-- > 0;) {
            const unsigned bit = (value >> bitIndex) & 1U;
            update(probabilities_[node], bit, total_, shift_);
            node = (node << 1) | bit;
        }
        return true;
    }

    int compare(const AzoTreeProbability& other, std::uint32_t value) const
    {
        std::uint32_t a = 1, b = 1;
        unsigned nodeA = 1, nodeB = 1;
        for (unsigned bitIndex = bits_; bitIndex-- > 0;) {
            if ((a | b) & ((total_ - 1U) << (32 - rangeBits_))) {
                a >>= rangeBits_;
                b >>= rangeBits_;
            }
            const unsigned bit = (value >> bitIndex) & 1U;
            const std::uint16_t pa = probabilities_[nodeA];
            const std::uint16_t pb = other.probabilities_[nodeB];
            a *= bit ? (total_ - pa) : pa;
            b *= bit ? (total_ - pb) : pb;
            nodeA = (nodeA << 1) | bit;
            nodeB = (nodeB << 1) | bit;
        }
        return a > b ? 1 : a < b ? -1 : 0;
    }

    unsigned bits() const { return bits_; }

private:
    static unsigned ceilLog2(unsigned value)
    {
        unsigned bits = 0;
        for (unsigned n = value - 1; n; n >>= 1) ++bits;
        return bits;
    }
    static void update(std::uint16_t& probability, unsigned bit,
                       unsigned total, unsigned shift)
    {
        if (bit) probability = static_cast<std::uint16_t>(probability - (probability >> shift));
        else probability = static_cast<std::uint16_t>(probability + ((total - probability) >> shift));
    }

    unsigned alphabet_;
    unsigned bits_;
    unsigned rangeBits_;
    unsigned total_;
    unsigned shift_;
    std::vector<std::uint16_t> probabilities_;
};

class AzoBoolState {
public:
    AzoBoolState() : probability_(256, 2048) {}

    bool decode(AzoRangeDecoder* range, unsigned* value)
    {
        if (!range || !value) return false;
        std::uint16_t& p = probability_[state_];
        if (!range->decodeBit(p, 12, value)) return false;
        if (*value) p = static_cast<std::uint16_t>(p - (p >> 6));
        else p = static_cast<std::uint16_t>(p + ((4096 - p) >> 6));
        state_ = ((state_ << 1) | *value) & 0xffU;
        return true;
    }

private:
    unsigned state_ = 0;
    std::vector<std::uint16_t> probability_;
};

class AzoPredictProbability {
public:
    AzoPredictProbability(unsigned keys, unsigned alphabet, unsigned shift)
        : keys_(keys), shift_(shift), fine_(), coarse_(), lucky_(keys, 0)
    {
        fine_.reserve(keys);
        for (unsigned i = 0; i < keys; ++i) fine_.emplace_back(alphabet);
        coarse_.reserve(keys >> shift);
        for (unsigned i = 0; i < (keys >> shift); ++i) coarse_.emplace_back(alphabet);
    }

    bool decode(AzoRangeDecoder* range, unsigned key, std::uint32_t* value)
    {
        if (!range || !value || key >= keys_) return false;
        AzoTreeProbability& fine = fine_[key];
        AzoTreeProbability& coarse = coarse_[key >> shift_];
        if (lucky_[key] >= 0) {
            if (!fine.decode(range, value) || !coarse.updateValue(*value)) return false;
        } else {
            if (!coarse.decode(range, value) || !fine.updateValue(*value)) return false;
        }
        const int cmp = fine.compare(coarse, *value);
        if (cmp > 0) ++lucky_[key];
        else if (cmp < 0) --lucky_[key];
        return true;
    }

private:
    unsigned keys_;
    unsigned shift_;
    std::vector<AzoTreeProbability> fine_;
    std::vector<AzoTreeProbability> coarse_;
    std::vector<int> lucky_;
};

template <typename T>
class AzoHistory {
public:
    AzoHistory(std::size_t size, T initial, bool sequence)
        : values_(size, T())
    {
        if (sequence)
            for (std::size_t i = 0; i < size; ++i) values_[i] = static_cast<T>(initial + i);
        else std::fill(values_.begin(), values_.end(), initial);
    }
    void add(T value)
    {
        for (std::size_t i = values_.size() - 1; i > 0; --i) values_[i] = values_[i - 1];
        values_[0] = value;
    }
    bool get(unsigned index, T* value)
    {
        if (!value || index >= values_.size()) return false;
        *value = values_[index];
        for (unsigned i = index; i > 0; --i) values_[i] = values_[i - 1];
        values_[0] = *value;
        return true;
    }
private:
    std::vector<T> values_;
};

bool decodeAzoBlock(const std::uint8_t* input, std::size_t inputSize,
                    std::size_t outputSize, std::vector<std::uint8_t>* output)
{
    AzoRangeDecoder range(input, inputSize);
    if (!range.initialize()) return false;
    AzoBoolState matchFlag, reuseFlag, shortFlag, reuseShortFlag;
    AzoTreeProbability distanceShort(2), historyShort(2), distanceLong(128), historyLong(128);
    AzoPredictProbability literals(256, 256, 5), lengths(128, 128, 4);
    AzoHistory<std::uint32_t> recentDistances(2, 1, true);
    AzoHistory<std::uint32_t> recentMatches(2, 0, true);
    AzoHistory<std::uint32_t> oldLengths(128, 2, true);
    AzoHistory<std::uint64_t> oldPositions(128, 0, false);
    std::vector<std::uint32_t> distBase(128), distExtra(128), lengthBase(128), lengthExtra(128);
    distBase[0] = 1;
    lengthBase[0] = 2;
    for (unsigned i = 1; i < 128; ++i) {
        distExtra[i] = i < 16 ? 0 : (i - 16) / 4;
        distBase[i] = distBase[i - 1] + (1U << distExtra[i - 1]);
        lengthExtra[i] = i < 32 ? 0 : (i - 32) / 8;
        lengthBase[i] = lengthBase[i - 1] + (1U << lengthExtra[i - 1]);
    }
    output->clear();
    output->reserve(outputSize);
    if (outputSize) {
        std::uint32_t first = 0;
        if (!literals.decode(&range, 0, &first)) return false;
        output->push_back(static_cast<std::uint8_t>(first));
    }
    while (output->size() < outputSize) {
        unsigned isMatch = 0;
        if (!matchFlag.decode(&range, &isMatch)) return false;
        if (!isMatch) {
            std::uint32_t literal = 0;
            if (!literals.decode(&range, output->back(), &literal)) return false;
            output->push_back(static_cast<std::uint8_t>(literal));
            continue;
        }
        unsigned reuse = 0;
        if (!reuseFlag.decode(&range, &reuse)) return false;
        std::uint32_t distance = 0;
        std::uint32_t length = 0;
        if (reuse) {
            unsigned isShort = 0;
            if (!reuseShortFlag.decode(&range, &isShort)) return false;
            unsigned index = 0;
            if (isShort) {
                std::uint32_t bit = 0;
                if (!historyShort.decode(&range, &bit) || !recentMatches.get(bit, &index)) return false;
            } else {
                if (!historyLong.decode(&range, &index)) return false;
                recentMatches.add(index);
            }
            std::uint64_t position = 0;
            if (!oldLengths.get(index, &length) || !oldPositions.get(index, &position) ||
                position >= output->size()) return false;
            distance = static_cast<std::uint32_t>(output->size() - position);
        } else {
            unsigned isShort = 0;
            if (!shortFlag.decode(&range, &isShort)) return false;
            if (isShort) {
                std::uint32_t index = 0;
                if (!distanceShort.decode(&range, &index) || !recentDistances.get(index, &distance)) return false;
            } else {
                std::uint32_t code = 0;
                if (!distanceLong.decode(&range, &code) || code >= 128) return false;
                distance = distBase[code];
                std::uint32_t extra = 0;
                if (distExtra[code] && !range.decodeUniform(distExtra[code], &extra)) return false;
                distance += extra;
                recentDistances.add(distance);
            }
            unsigned code = 0;
            while (code + 1 < 128 && distBase[code + 1] <= distance) ++code;
            if (!lengths.decode(&range, code, &length) || length >= 128) return false;
            const std::uint32_t extraBits = lengthExtra[length];
            std::uint32_t extra = 0;
            if (extraBits && !range.decodeUniform(extraBits, &extra)) return false;
            length = lengthBase[length] + extra;
            oldLengths.add(length);
            oldPositions.add(output->size());
        }
        if (!distance || distance > output->size() || length > outputSize - output->size()) return false;
        for (std::uint32_t i = 0; i < length; ++i)
            output->push_back((*output)[output->size() - distance]);
    }
    return range.consumed() <= inputSize;
}

std::uint32_t be32(const std::uint8_t* p)
{
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | p[3];
}

bool decodeAzo(const std::uint8_t* input, std::size_t inputSize,
               std::size_t expected, std::vector<std::uint8_t>* output)
{
    if (!input || inputSize < 14 || !output || input[0] != 0x31 || (input[1] & ~1U)) return false;
    const bool x86 = (input[1] & 1U) != 0;
    std::size_t pos = 2;
    output->clear();
    output->reserve(expected);
    bool terminated = false;
    while (pos + 12 <= inputSize) {
        const std::uint32_t blockSize = be32(input + pos);
        const std::uint32_t packedSize = be32(input + pos + 4);
        const std::uint32_t check = be32(input + pos + 8);
        pos += 12;
        if (!blockSize && !packedSize && !check) { terminated = true; break; }
        if (!blockSize || (blockSize ^ packedSize) != check ||
            packedSize > inputSize - pos || blockSize > expected - output->size()) return false;
        std::vector<std::uint8_t> block;
        if (packedSize == blockSize) block.assign(input + pos, input + pos + packedSize);
        else if (!decodeAzoBlock(input + pos, packedSize, blockSize, &block)) return false;
        if (x86 && block.size() >= 5) {
            for (std::size_t i = 0; i + 4 < block.size();) {
                if ((block[i] == 0xe8 || block[i] == 0xe9) &&
                    (block[i + 4] == 0 || block[i + 4] == 0xff)) {
                    const std::uint32_t address = u32(block.data() + i + 1) -
                        static_cast<std::uint32_t>(i);
                    const std::uint32_t fixed = (address & 0x01000000U)
                        ? (address | 0xff000000U) : (address & 0x00ffffffU);
                    block[i + 1] = std::uint8_t(fixed);
                    block[i + 2] = std::uint8_t(fixed >> 8);
                    block[i + 3] = std::uint8_t(fixed >> 16);
                    block[i + 4] = std::uint8_t(fixed >> 24);
                    i += 5;
                } else ++i;
            }
        }
        output->insert(output->end(), block.begin(), block.end());
        pos += packedSize;
    }
    return terminated && pos == inputSize && output->size() == expected;
}

void updateZipCrypto(std::uint32_t keys[3], std::uint8_t value)
{
    const auto& table = compression::crc32Table();
    keys[0] = (keys[0] >> 8) ^ table[0][(keys[0] ^ value) & 0xffU];
    keys[1] = (keys[1] + (keys[0] & 0xffU)) * UINT32_C(134775813) + 1U;
    keys[2] = (keys[2] >> 8) ^ table[0][(keys[2] ^ (keys[1] >> 24)) & 0xffU];
}

std::uint8_t decryptZipCrypto(std::uint32_t keys[3], std::uint8_t value)
{
    const std::uint32_t temp = keys[2] | 2U;
    const std::uint8_t plain = static_cast<std::uint8_t>(value ^
        ((temp * (temp ^ 1U)) >> 8));
    updateZipCrypto(keys, plain);
    return plain;
}

QByteArray pbkdf2Sha1(const QByteArray& password, const std::uint8_t* salt,
                      std::size_t saltSize, std::size_t outputSize)
{
    QByteArray output;
    output.reserve(static_cast<int>(outputSize));
    for (std::uint32_t block = 1; output.size() < static_cast<int>(outputSize); ++block) {
        QByteArray initial(reinterpret_cast<const char*>(salt), static_cast<int>(saltSize));
        initial.append(char(block >> 24));
        initial.append(char(block >> 16));
        initial.append(char(block >> 8));
        initial.append(char(block));
        QByteArray u = QMessageAuthenticationCode::hash(initial, password, QCryptographicHash::Sha1);
        QByteArray result = u;
        for (unsigned i = 1; i < 1000; ++i) {
            u = QMessageAuthenticationCode::hash(u, password, QCryptographicHash::Sha1);
            for (int n = 0; n < result.size(); ++n) result[n] = char(result[n] ^ u[n]);
        }
        output.append(result);
    }
    output.truncate(static_cast<int>(outputSize));
    return output;
}

std::uint32_t rol32(std::uint32_t value, unsigned count)
{
    count &= 31U;
    return count ? (value << count) | (value >> (32 - count)) : value;
}

std::uint32_t ror32(std::uint32_t value, unsigned count)
{
    count &= 31U;
    return count ? (value >> count) | (value << (32 - count)) : value;
}

class LeaCipher {
public:
    explicit LeaCipher(const std::uint8_t* key, std::size_t size)
    {
        static const std::uint32_t delta[8] = {
            0xc3efe9dbU, 0x44626b02U, 0x79e27c8aU, 0x78df30ecU,
            0x715ea49eU, 0xc785da0aU, 0xe04ef22aU, 0xe5c40957U
        };
        const unsigned words = static_cast<unsigned>(size / 4);
        rounds_ = words == 4 ? 24 : words == 8 ? 32 : 0;
        std::uint32_t state[8] = {};
        for (unsigned i = 0; i < words; ++i) state[i] = u32(key + i * 4);
        roundKeys_.resize(rounds_ * 6);
        for (unsigned i = 0; i < rounds_; ++i) {
            std::uint32_t* rk = roundKeys_.data() + i * 6;
            if (words == 4) {
                const std::uint32_t d = delta[i % 4];
                state[0] = rol32(state[0] + rol32(d, i), 1);
                state[1] = rol32(state[1] + rol32(d, i + 1), 3);
                state[2] = rol32(state[2] + rol32(d, i + 2), 6);
                state[3] = rol32(state[3] + rol32(d, i + 3), 11);
                rk[0] = state[0]; rk[1] = state[1]; rk[2] = state[2];
                rk[3] = state[1]; rk[4] = state[3]; rk[5] = state[1];
            } else {
                for (unsigned j = 0; j < 6; ++j) {
                    const unsigned index = (6 * i + j) % 8;
                    state[index] = rol32(state[index] + rol32(delta[i % 8], i + j),
                        j == 0 ? 1 : j == 1 ? 3 : j == 2 ? 6 : j == 3 ? 11 : j == 4 ? 13 : 17);
                    rk[j] = state[index];
                }
            }
        }
    }

    void encrypt(const std::uint8_t* input, std::uint8_t* output) const
    {
        std::uint32_t x[4] = {u32(input), u32(input + 4), u32(input + 8), u32(input + 12)};
        for (unsigned i = 0; i < rounds_; ++i) {
            const std::uint32_t* rk = roundKeys_.data() + i * 6;
            std::uint32_t next[4];
            next[0] = rol32((x[0] ^ rk[0]) + (x[1] ^ rk[1]), 9);
            next[1] = ror32((x[1] ^ rk[2]) + (x[2] ^ rk[3]), 5);
            next[2] = ror32((x[2] ^ rk[4]) + (x[3] ^ rk[5]), 3);
            next[3] = x[0];
            std::copy(next, next + 4, x);
        }
        for (unsigned i = 0; i < 4; ++i) {
            output[i * 4] = std::uint8_t(x[i]);
            output[i * 4 + 1] = std::uint8_t(x[i] >> 8);
            output[i * 4 + 2] = std::uint8_t(x[i] >> 16);
            output[i * 4 + 3] = std::uint8_t(x[i] >> 24);
        }
    }

private:
    unsigned rounds_ = 0;
    std::vector<std::uint32_t> roundKeys_;
};

bool decryptEggPayload(const EggFile& entry, const QString& password,
                       const std::vector<std::uint8_t>& ciphertext,
                       std::vector<std::uint8_t>* plaintext)
{
    if (!plaintext) return false;
    *plaintext = ciphertext;
    if (!entry.hasEncryption) return true;
    if (password.isEmpty()) return false;
    const QByteArray passwordBytes = password.toUtf8();
    if (entry.crypto == 0) {
        if (entry.cryptoInfo.size() != 16) return false;
        std::uint32_t keys[3] = {0x12345678U, 0x23456789U, 0x34567890U};
        for (unsigned char c : passwordBytes) updateZipCrypto(keys, c);
        std::uint8_t last = 0;
        for (unsigned i = 0; i < 12; ++i)
            last = decryptZipCrypto(keys, entry.cryptoInfo[i]);
        const std::uint32_t expected = u32(entry.cryptoInfo.data() + 12);
        if (last != std::uint8_t(expected >> 24)) return false;
        for (std::uint8_t& c : *plaintext) c = decryptZipCrypto(keys, c);
        return true;
    }
    const bool is256 = entry.crypto == 2 || entry.crypto == 6;
    const std::size_t keySize = is256 ? 32 : 16;
    const std::size_t saltSize = is256 ? 16 : 8;
    if (entry.cryptoInfo.size() != saltSize + 2 &&
        entry.cryptoInfo.size() != saltSize + 12) return false;
    const QByteArray derived = pbkdf2Sha1(passwordBytes, entry.cryptoInfo.data(),
                                          saltSize, keySize * 2 + 2);
    if (derived.size() != int(keySize * 2 + 2) ||
        std::memcmp(derived.constData() + keySize * 2,
                    entry.cryptoInfo.data() + saltSize, 2) != 0) return false;
    if (entry.cryptoInfo.size() == saltSize + 12) {
        const QByteArray message(reinterpret_cast<const char*>(ciphertext.data()),
                                 static_cast<int>(ciphertext.size()));
        const QByteArray tag = QMessageAuthenticationCode::hash(
            message, derived.mid(static_cast<int>(keySize), static_cast<int>(keySize)),
            QCryptographicHash::Sha1);
        if (tag.size() < 10 || std::memcmp(tag.constData(),
                entry.cryptoInfo.data() + saltSize + 2, 10) != 0) return false;
    }
    if (entry.crypto == 1 || entry.crypto == 2) {
        compression::initializeAesTables();
        alignas(16) UInt32 state[AES_NUM_IVMRK_WORDS] = {};
        Aes_SetKey_Enc(state + 4,
            reinterpret_cast<const Byte*>(derived.constData()), static_cast<unsigned>(keySize));
        std::uint8_t iv[16] = {};
        AesCbc_Init(state, iv);
        const std::size_t padded = (plaintext->size() + 15U) & ~std::size_t(15U);
        plaintext->resize(padded, 0);
        if (padded && !g_AesCtr_Code) return false;
        if (padded) g_AesCtr_Code(state, plaintext->data(), padded / 16);
        plaintext->resize(ciphertext.size());
        std::memset(state, 0, sizeof(state));
        return true;
    }
    if (entry.crypto == 5 || entry.crypto == 6) {
        LeaCipher cipher(reinterpret_cast<const std::uint8_t*>(derived.constData()), keySize);
        std::uint8_t counter[16] = {};
        for (std::size_t offset = 0; offset < plaintext->size(); offset += 16) {
            std::uint8_t stream[16];
            cipher.encrypt(counter, stream);
            const std::size_t count = std::min<std::size_t>(16, plaintext->size() - offset);
            for (std::size_t i = 0; i < count; ++i) (*plaintext)[offset + i] ^= stream[i];
            for (int i = 15; i >= 0; --i) if (++counter[i]) break;
        }
        return true;
    }
    return false;
}

bool decodeBlock(const EggBlock& block, const std::vector<std::uint8_t>& packed,
                 std::vector<std::uint8_t>* output)
{
    if (!output || packed.size() != block.packed) return false;
    output->clear();
    const std::size_t expected = block.unpacked;
    bool ok = false;
    if (block.method == 0) {
        if (packed.size() == expected) { *output = packed; ok = true; }
    } else if (block.method == 1) {
        ok = compression::inflateRawExact(packed.data(), packed.size(), expected,
                                          nullptr, output);
    } else if (block.method == 2) {
        ok = compression::decompressBzip2(packed.data(), packed.size(), expected,
                                           false, output) && output->size() == expected;
    } else if (block.method == 3) {
        ok = decodeAzo(packed.data(), packed.size(), expected, output);
    } else if (block.method == 4 && packed.size() >= 9) {
        ok = compression::decodeLzmaRaw(packed.data() + 9, packed.size() - 9,
                                         packed.data() + 4, 5, expected, output);
    }
    return ok && output->size() == expected &&
           compression::crc32(output->data(), output->size()) == block.crc;
}

class EggSolidData {
public:
    EggSolidData(std::vector<EggFile> entries, fs::ByteStorePtr archive,
                 QString password, std::uint64_t expectedSize)
        : entries_(std::move(entries)), archive_(std::move(archive)),
          password_(std::move(password)), expectedSize_(expectedSize) {}

    bool read(std::uint64_t offset, std::uint8_t* output, std::size_t size) const
    {
        load();
        if (!valid_ || offset > decoded_.size() || size > decoded_.size() - offset)
            return false;
        if (size) std::memcpy(output, decoded_.data() + offset, size);
        return true;
    }

    bool valid() const
    {
        load();
        return valid_;
    }

private:
    void load() const
    {
        std::call_once(once_, [this] {
            try {
                std::uint64_t total = 0;
                std::vector<EggBlock> blocks;
                for (const EggFile& entry : entries_) {
                    for (const EggBlock& block : entry.blocks) {
                        if (block.unpacked > expectedSize_ - total) return;
                        total += block.unpacked;
                        blocks.push_back(block);
                    }
                }
                if (total != expectedSize_) return;

                std::vector<std::vector<std::uint8_t>> clearBlocks;
                clearBlocks.reserve(blocks.size());
                for (const EggFile& entry : entries_) {
                    std::vector<std::uint8_t> packed;
                    std::size_t packedSize = 0;
                    for (const EggBlock& block : entry.blocks) {
                        if (block.packed > std::numeric_limits<std::size_t>::max() - packedSize)
                            return;
                        packedSize += block.packed;
                    }
                    packed.reserve(packedSize);
                    for (const EggBlock& block : entry.blocks) {
                        const std::vector<std::uint8_t> part = archive_->readRange(
                            static_cast<std::int64_t>(block.offset), block.packed);
                        if (part.size() != block.packed) return;
                        packed.insert(packed.end(), part.begin(), part.end());
                    }
                    std::vector<std::uint8_t> clear;
                    if (!decryptEggPayload(entry, password_, packed, &clear)) return;
                    std::size_t offset = 0;
                    for (const EggBlock& block : entry.blocks) {
                        if (offset > clear.size() || block.packed > clear.size() - offset)
                            return;
                        clearBlocks.emplace_back(
                            clear.begin() + static_cast<std::ptrdiff_t>(offset),
                            clear.begin() + static_cast<std::ptrdiff_t>(offset + block.packed));
                        offset += block.packed;
                    }
                    if (offset != clear.size()) return;
                }

                const bool continuousDeflate = !blocks.empty() &&
                    std::all_of(blocks.begin(), blocks.end(), [](const EggBlock& block) {
                        return block.method == 1;
                    });
                decoded_.reserve(static_cast<std::size_t>(expectedSize_));
                if (continuousDeflate) {
                    std::vector<std::uint8_t> packed;
                    std::size_t packedSize = 0;
                    for (const std::vector<std::uint8_t>& part : clearBlocks) {
                        if (part.size() > std::numeric_limits<std::size_t>::max() - packedSize)
                            return;
                        packedSize += part.size();
                    }
                    packed.reserve(packedSize);
                    for (const std::vector<std::uint8_t>& part : clearBlocks)
                        packed.insert(packed.end(), part.begin(), part.end());
                    if (!compression::inflateRawExact(packed.data(), packed.size(),
                            static_cast<std::size_t>(expectedSize_), nullptr, &decoded_)) return;
                    std::size_t outputOffset = 0;
                    for (const EggBlock& block : blocks) {
                        const std::size_t amount = block.unpacked;
                        if (compression::crc32(decoded_.data() + outputOffset, amount) != block.crc) {
                            decoded_.clear();
                            return;
                        }
                        outputOffset += amount;
                    }
                } else {
                    for (std::size_t i = 0; i < blocks.size(); ++i) {
                        const EggBlock& block = blocks[i];
                        std::vector<std::uint8_t> output;
                        if (!decodeBlock(block, clearBlocks[i], &output)) {
                            decoded_.clear();
                            return;
                        }
                        decoded_.insert(decoded_.end(), output.begin(), output.end());
                    }
                }
                valid_ = decoded_.size() == expectedSize_;
            } catch (...) {
                decoded_.clear();
                valid_ = false;
            }
        });
    }

    std::vector<EggFile> entries_;
    fs::ByteStorePtr archive_;
    QString password_;
    std::uint64_t expectedSize_;
    mutable std::once_flag once_;
    mutable bool valid_ = false;
    mutable std::vector<std::uint8_t> decoded_;
};

class EggMemberStore final : public fs::IByteStore {
public:
    EggMemberStore(EggFile entry, fs::ByteStorePtr archive, QString password,
                   std::shared_ptr<EggSolidData> solidData, std::uint64_t solidOffset)
        : entry_(std::move(entry)), archive_(std::move(archive)),
          password_(std::move(password)), solidData_(std::move(solidData)),
          solidOffset_(solidOffset) {}

    std::int64_t capacity() const override { return static_cast<std::int64_t>(entry_.unpacked); }
    bool cheapRandomAccess() const override { return false; }
    bool validate() const override
    {
        if (solidData_) return solidData_->valid();
        load();
        return valid_;
    }
    int read(std::int64_t offset, std::uint8_t* destination, int count) const override
    {
        if (offset < 0 || count <= 0 || !destination ||
            std::uint64_t(offset) >= entry_.unpacked) return 0;
        if (solidData_) {
            const std::size_t amount = static_cast<std::size_t>(std::min<std::uint64_t>(
                entry_.unpacked - std::uint64_t(offset), static_cast<std::uint64_t>(count)));
            return solidData_->read(solidOffset_ + std::uint64_t(offset), destination, amount)
                ? static_cast<int>(amount) : 0;
        }
        load();
        if (!valid_) return 0;
        const std::size_t start = static_cast<std::size_t>(offset);
        const std::size_t amount = std::min<std::size_t>(
            decoded_.size() - start, static_cast<std::size_t>(count));
        std::memcpy(destination, decoded_.data() + start, amount);
        return static_cast<int>(amount);
    }

private:
    void load() const
    {
        std::call_once(once_, [this] {
            try {
                std::vector<std::uint8_t> packedAll;
                std::size_t packedSize = 0;
                for (const EggBlock& block : entry_.blocks) {
                    if (block.packed > std::numeric_limits<std::size_t>::max() - packedSize) return;
                    packedSize += block.packed;
                }
                packedAll.reserve(packedSize);
                for (const EggBlock& block : entry_.blocks) {
                    const std::vector<std::uint8_t> part = archive_->readRange(
                        static_cast<std::int64_t>(block.offset), block.packed);
                    if (part.size() != block.packed) return;
                    packedAll.insert(packedAll.end(), part.begin(), part.end());
                }
                std::vector<std::uint8_t> clearAll;
                if (!decryptEggPayload(entry_, password_, packedAll, &clearAll)) return;
                decoded_.reserve(static_cast<std::size_t>(entry_.unpacked));
                std::size_t packedOffset = 0;
                for (const EggBlock& block : entry_.blocks) {
                    const std::vector<std::uint8_t> packed(
                        clearAll.begin() + static_cast<std::ptrdiff_t>(packedOffset),
                        clearAll.begin() + static_cast<std::ptrdiff_t>(packedOffset + block.packed));
                    packedOffset += block.packed;
                    std::vector<std::uint8_t> output;
                    if (packed.size() != block.packed || !decodeBlock(block, packed, &output)) {
                        decoded_.clear();
                        return;
                    }
                    decoded_.insert(decoded_.end(), output.begin(), output.end());
                }
                valid_ = decoded_.size() == entry_.unpacked;
            } catch (...) {
                decoded_.clear();
                valid_ = false;
            }
        });
    }

    EggFile entry_;
    fs::ByteStorePtr archive_;
    QString password_;
    std::shared_ptr<EggSolidData> solidData_;
    std::uint64_t solidOffset_;
    mutable std::once_flag once_;
    mutable bool valid_ = false;
    mutable std::vector<std::uint8_t> decoded_;
};

struct VolumeInfo {
    std::uint32_t id = 0;
    std::uint32_t previous = 0;
    std::uint32_t next = 0;
    std::uint64_t dataStart = 0;
};

bool volumeInfo(const fs::ByteStorePtr& store, VolumeInfo* info)
{
    if (!store || !info || store->capacity() < 18) return false;
    std::uint8_t header[14];
    if (!readAt(store, 0, header, sizeof(header)) || u32(header) != kEgg) return false;
    info->id = u32(header + 6);
    std::uint64_t pos = 14;
    for (;;) {
        std::uint32_t sig = 0;
        if (!read32At(store, pos, &sig)) return false;
        pos += 4;
        if (sig == kEnd) { info->dataStart = pos; return true; }
        std::uint8_t flags = 0;
        std::uint32_t size = 0;
        if (sig != kSplitInfo && sig != kSolidInfo && sig != kSkip && sig != kGlobalEncrypt)
            return false;
        if (!readExtra(store, &pos, &flags, &size)) return false;
        if (sig == kSplitInfo) {
            if (size < 8 || !readAt(store, pos, header, 8)) return false;
            info->previous = u32(header);
            info->next = u32(header + 4);
        }
        pos += size;
    }
}

fs::ByteStorePtr assembleVolumes(const QString& filePath, const fs::ByteStorePtr& first,
                                 QString* error)
{
    VolumeInfo current;
    if (!volumeInfo(first, &current)) return first;
    if (!current.next) return first;
    std::vector<fs::ByteStorePtr> parts;
    std::set<std::uint32_t> visited;
    visited.insert(current.id);
    parts.push_back(first);
    const QDir directory = QFileInfo(filePath).dir();
    for (unsigned count = 0; current.next && count < 10000; ++count) {
        const std::uint32_t wanted = current.next;
        if (!visited.insert(wanted).second) {
            if (error) *error = QStringLiteral("Cycle in EGG volume chain");
            return nullptr;
        }
        fs::ByteStorePtr found;
        VolumeInfo nextInfo;
        for (const QString& name : directory.entryList(QDir::Files | QDir::Readable)) {
            if (QFileInfo(name).suffix().compare(QLatin1String("egg"), Qt::CaseInsensitive) != 0)
                continue;
            const fs::ByteStorePtr candidate = fileStore(directory.filePath(name));
            VolumeInfo probe;
            if (candidate && volumeInfo(candidate, &probe) && probe.id == wanted) {
                if (found) {
                    if (error) *error = QStringLiteral("Ambiguous EGG volume identifier");
                    return nullptr;
                }
                found = candidate;
                nextInfo = probe;
            }
        }
        if (!found || nextInfo.previous != current.id || nextInfo.dataStart >=
            std::uint64_t(found->capacity())) {
            if (error) *error = QStringLiteral("Required EGG continuation volume is missing");
            return nullptr;
        }
        parts.push_back(std::make_shared<fs::SubStore>(found,
            static_cast<std::int64_t>(nextInfo.dataStart),
            found->capacity() - static_cast<std::int64_t>(nextInfo.dataStart)));
        current = nextInfo;
    }
    if (current.next) {
        if (error) *error = QStringLiteral("EGG volume chain exceeds safety limit");
        return nullptr;
    }
    return std::make_shared<fs::ConcatStore>(std::move(parts));
}

} // namespace

ModulePtr EggModule::open(const QString& filePath, const QString& password)
{
    return open(filePath, filePath, password);
}

ModulePtr EggModule::open(const QString& filePath, const QString& sourceName,
                          const QString& password)
{
    const fs::ByteStorePtr physical = fileStore(filePath);
    if (!physical) return open(physical, sourceName, password);
    QString volumeError;
    const fs::ByteStorePtr archive = assembleVolumes(filePath, physical, &volumeError);
    if (!archive) {
        auto module = peare::makeUnique<EggModule>();
        module->info_.filePath = sourceName;
        module->info_.format = ModuleFormat::EGG;
        module->info_.description = QStringLiteral("EGG archive");
        module->info_.error = volumeError;
        return ModulePtr(std::move(module));
    }
    return open(archive, sourceName, password);
}

ModulePtr EggModule::open(const QByteArray& data, const QString& logicalName,
                          const QString& password)
{
    return open(std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()),
        static_cast<std::size_t>(data.size())), logicalName, password);
}

ModulePtr EggModule::open(const fs::ByteStorePtr& file, const QString& sourceName,
                          const QString& password)
{
    auto module = peare::makeUnique<EggModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::EGG;
    module->info_.description = QStringLiteral("EGG archive");
    std::vector<EggFile> entries;
    bool solid = false;
    bool encrypted = false;
    QString error;
    if (!parseArchive(file, &entries, &solid, &encrypted, &error)) {
        module->info_.error = error.isEmpty()
            ? QStringLiteral("Invalid or damaged EGG archive") : error;
        return ModulePtr(std::move(module));
    }
    std::shared_ptr<EggSolidData> solidData;
    if (solid) {
        std::uint64_t totalSize = 0;
        std::uint64_t totalBlocks = 0;
        for (const EggFile& item : entries) {
            if (item.unpacked > kMaxExpandedMember - totalSize) {
                module->info_.error = QStringLiteral("EGG solid stream exceeds the safety limit");
                return ModulePtr(std::move(module));
            }
            totalSize += item.unpacked;
            for (const EggBlock& block : item.blocks) {
                if (totalBlocks > totalSize || block.unpacked > totalSize - totalBlocks) {
                    module->info_.error = QStringLiteral("Invalid EGG solid block sizes");
                    return ModulePtr(std::move(module));
                }
                totalBlocks += block.unpacked;
            }
        }
        if (totalSize != totalBlocks) {
            module->info_.error = QStringLiteral("EGG solid block sizes do not match its entries");
            return ModulePtr(std::move(module));
        }
        solidData = std::make_shared<EggSolidData>(entries, file, password, totalSize);
    }
    std::map<std::uint32_t, QStringList> paths;
    std::uint64_t solidOffset = 0;
    for (EggFile& item : entries) {
        if (item.hasParent) {
            const auto parent = paths.find(item.parentId);
            if (parent == paths.end()) {
                module->info_.error = QStringLiteral("EGG member references an unknown parent path");
                module->resources_.clear();
                return ModulePtr(std::move(module));
            }
            item.path = parent->second + item.path;
        }
        paths[item.id] = item.path;
        paths[item.id].push_back(item.name);
        ResourceEntry entry;
        const bool directory = (item.attributes & 0x80) != 0;
        entry.type = directory ? QStringLiteral("EGG_DIR") : QStringLiteral("EGG_FILE");
        entry.name = item.name;
        entry.hierarchyPath = item.path;
        entry.dataSize = item.unpacked;
        entry.isDirectory = directory;
        entry.isEmbeddedFile = !directory;
        if (!directory) entry.content = std::make_shared<EggMemberStore>(
            item, file, password, solidData, solidOffset);
        if (solid) solidOffset += item.unpacked;
        module->resources_.push_back(std::move(entry));
    }
    if (encrypted && password.isEmpty()) module->info_.openError = ModuleOpenError::PasswordRequired;
    module->info_.description = QStringLiteral("EGG archive (%1 entries%2)")
        .arg(entries.size()).arg(solid ? QStringLiteral(", solid") : QString());
    return ModulePtr(std::move(module));
}

} // namespace peare

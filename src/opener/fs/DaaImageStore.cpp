#include "DaaImageStore.h"

#include "../modules/DeflateDecoder.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <new>
#include <utility>

namespace peare {
namespace fs {
namespace {

const std::size_t kHeaderSize = 0x4c;
const std::size_t kVolumeHeaderSize = 100;
const std::uint32_t kDaaVersion10 = 0x100;
const std::uint32_t kDaaChunkSize = 64 * 1024;
const std::uint32_t kMaxStoredChunk = 2 * kDaaChunkSize;

std::uint32_t readLe32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t readLe64(const std::uint8_t* p)
{
    return std::uint64_t(readLe32(p)) | (std::uint64_t(readLe32(p + 4)) << 32);
}

std::uint32_t crc32(const std::uint8_t* data, std::size_t size)
{
    std::uint32_t crc = 0xffffffffU;
    for (std::size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320U & (0U - (crc & 1U)));
    }
    return ~crc;
}

bool readExact(const ByteStorePtr& source, std::int64_t offset,
               std::uint8_t* output, int size)
{
    return source && offset >= 0 && size >= 0 && offset <= source->capacity() &&
           size <= source->capacity() - offset &&
           source->readExactlyChecked(offset, output, size);
}

bool hasPrefix(const std::uint8_t* data, const char* text, std::size_t size)
{
    return std::memcmp(data, text, size) == 0;
}

std::vector<std::uint8_t> makePermutation(const std::vector<std::uint8_t>& password,
                                          std::size_t byteCount)
{
    const unsigned count = static_cast<unsigned>(byteCount * 2);
    std::array<int, 256> available;
    std::array<std::uint8_t, 256> table;
    for (unsigned i = 0; i < available.size(); ++i) available[i] = static_cast<int>(i);

    unsigned a = 0;
    unsigned p = 1;
    unsigned s = 0;
    unsigned i = 0;
    unsigned c = 0;
    if (count <= 64) {
        a = password[0] >> 5;
        if (a >= count) a = count - 1;
        for (c = 0; c < count; ++c) {
            for (s = 0; s != 11;) {
                if (++a == count) a = 0;
                if (available[a] != -1) ++s;
            }
            table[c] = static_cast<std::uint8_t>(a);
            available[a] = -1;
        }
    } else {
        a = password[0];
        const unsigned boundary = count - 32;
        a >>= 5;
        available[a + 32] = -1;
        table[0] = static_cast<std::uint8_t>(a + 32);
        for (s = 1; s < boundary; ++s) {
            c = 11;
            if (p < password.size()) {
                c = password[p++];
                if (c == 0) c = 11;
            }
            for (i = 0; i != c;) {
                if (++a == count) a = 32;
                if (available[a] != -1) ++i;
            }
            available[a] = -1;
            table[s] = static_cast<std::uint8_t>(a);
        }
        i = password[0] & 7;
        if (i == 0) i = 7;
        for (; s < count; ++s) {
            for (c = 0; c != i;) {
                if (++a == count) a = 0;
                if (available[a] != -1) ++c;
            }
            available[a] = -1;
            table[s] = static_cast<std::uint8_t>(a);
        }

        for (i = 0; i < count; ++i) available[i] = table[i];
        i = password[0] & 24;
        if (i != 0) {
            a = 0;
            for (s = 0; s < count; ++s) {
                for (c = 0; c != i;) {
                    if (++a == count) a = 0;
                    if (available[a] != -1) ++c;
                }
                c = static_cast<unsigned>(available[a]);
                available[a] = -1;
                table[s] = static_cast<std::uint8_t>(c);
            }
        }
    }
    return std::vector<std::uint8_t>(table.begin(), table.begin() + count);
}

void transformBlock(std::uint8_t* data, std::size_t size,
                    const std::uint8_t* permutation)
{
    std::array<std::uint8_t, 128> output = {};
    for (std::size_t i = 0; i < size; ++i) {
        const std::uint8_t nibbles[2] = {
            static_cast<std::uint8_t>(data[i] & 0x0f),
            static_cast<std::uint8_t>(data[i] >> 4)
        };
        for (std::size_t n = 0; n < 2; ++n) {
            const std::uint8_t target = permutation[i * 2 + n];
            output[target >> 1] |= static_cast<std::uint8_t>(
                nibbles[n] << ((target & 1) ? 4 : 0));
        }
    }
    std::copy(output.begin(), output.begin() + size, data);
}

class DaaDataStore final : public IByteStore {
public:
    struct Segment {
        ByteStorePtr source;
        std::int64_t offset;
        std::int64_t length;
        std::int64_t logicalEnd;
    };

    explicit DaaDataStore(std::vector<Segment> segments, std::int64_t capacity)
        : segments_(std::move(segments)), capacity_(capacity) {}

    std::int64_t capacity() const override { return capacity_; }

    bool validate() const override
    {
        for (const Segment& segment : segments_)
            if (!segment.source || !segment.source->validate()) return false;
        return true;
    }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override
    {
        if (!dst || pos < 0 || count <= 0 || pos >= capacity_) return 0;
        const int wanted = static_cast<int>(std::min<std::int64_t>(count, capacity_ - pos));
        int copied = 0;
        while (copied < wanted) {
            std::vector<Segment>::const_iterator segment = std::upper_bound(
                segments_.begin(), segments_.end(), pos,
                [](std::int64_t value, const Segment& item) { return value < item.logicalEnd; });
            if (segment == segments_.end()) return -1;
            const std::int64_t logicalStart = segment == segments_.begin()
                ? 0 : (segment - 1)->logicalEnd;
            const std::int64_t within = pos - logicalStart;
            const std::int64_t available = segment->length - within;
            if (available <= 0) return -1;
            const int amount = static_cast<int>(std::min<std::int64_t>(wanted - copied, available));
            if (!readExact(segment->source, segment->offset + within, dst + copied, amount))
                return -1;
            copied += amount;
            pos += amount;
        }
        return copied;
    }

private:
    std::vector<Segment> segments_;
    std::int64_t capacity_;
};

}  // namespace

std::shared_ptr<DaaImageStore> DaaImageStore::open(const ByteStorePtr& source,
                                                  const std::string& password,
                                                  std::string* error)
{
    return open(std::vector<ByteStorePtr>(1, source), password, error);
}

std::shared_ptr<DaaImageStore> DaaImageStore::open(
    const std::vector<ByteStorePtr>& parts, const std::string& password,
    std::string* error)
{
    std::shared_ptr<DaaImageStore> image = std::make_shared<DaaImageStore>();
    if (parts.empty() || !parts[0] || parts[0]->capacity() < static_cast<std::int64_t>(kHeaderSize)) {
        image->fail("Truncated DAA header");
    } else {
        std::uint8_t header[kHeaderSize];
        if (!readExact(parts[0], 0, header, static_cast<int>(kHeaderSize))) {
            image->fail("Cannot read DAA header");
        } else if (!hasPrefix(header, "DAA", 3) || hasPrefix(header, "DAA VOL", 7)) {
            image->fail("Invalid DAA signature");
        } else if (readLe32(header + 0x14) != kDaaVersion10) {
            image->fail("Unsupported DAA version");
        } else if (readLe32(header + 0x1c) != 1 || readLe32(header + 0x20) != 0) {
            image->fail("Invalid DAA header flags");
        } else if (crc32(header, 0x48) != readLe32(header + 0x48)) {
            image->fail("DAA header checksum mismatch");
        } else {
            const std::uint32_t tableOffset = readLe32(header + 0x10);
            const std::uint32_t dataOffset = readLe32(header + 0x18);
            const std::uint32_t chunkSize = readLe32(header + 0x24);
            const std::uint64_t imageSize = readLe64(header + 0x28);
            const std::uint64_t declaredFileSize = readLe64(header + 0x30);
            if (imageSize == 0 || imageSize > static_cast<std::uint64_t>(
                    std::numeric_limits<std::int64_t>::max())) {
                image->fail("Invalid DAA image size");
            } else if (chunkSize != kDaaChunkSize) {
                image->fail("Invalid DAA 1.0 chunk size");
            } else if (tableOffset < kHeaderSize || dataOffset < tableOffset ||
                       dataOffset > static_cast<std::uint64_t>(parts[0]->capacity())) {
                image->fail("DAA table or data offset is outside the first volume");
            } else {
                bool hasSplitRecord = false;
                bool hasPasswordRecord = false;
                std::uint32_t passwordCrc = 0;
                std::uint8_t encryptedKey[128] = {};
                std::uint64_t recordOffset = kHeaderSize;
                while (recordOffset < tableOffset) {
                    std::uint8_t record[16];
                    if (tableOffset - recordOffset < 8 ||
                        !readExact(parts[0], static_cast<std::int64_t>(recordOffset), record, 8)) {
                        image->fail("Invalid DAA metadata record bounds");
                        break;
                    }
                    const std::uint32_t type = readLe32(record);
                    const std::uint32_t length = readLe32(record + 4);
                    if (length < 8 || length > tableOffset - recordOffset) {
                        image->fail("Invalid DAA metadata record length");
                        break;
                    }
                    if (type == 1) {
                        if (hasSplitRecord) {
                            image->fail("Duplicate DAA split metadata record");
                            break;
                        }
                        hasSplitRecord = true;
                    } else if (type == 3) {
                        if (hasPasswordRecord || length < 144 ||
                            !readExact(parts[0], static_cast<std::int64_t>(recordOffset), record, 16) ||
                            readLe32(record + 8) != 0 ||
                            !readExact(parts[0], static_cast<std::int64_t>(recordOffset + 16),
                                       encryptedKey, sizeof(encryptedKey))) {
                            image->fail("Unsupported or malformed DAA password record");
                            break;
                        }
                        passwordCrc = readLe32(record + 12);
                        hasPasswordRecord = true;
                    }
                    recordOffset += length;
                }

                if (image->error_.empty()) {
                    if (recordOffset != tableOffset) {
                        image->fail("DAA metadata records do not end at the chunk table");
                    } else if (hasPasswordRecord) {
                        std::vector<std::uint8_t> passwordBytes(password.begin(), password.end());
                        passwordBytes.push_back(0);
                        image->cryptoTables_.resize(129);
                        for (std::size_t size = 1; size <= 128; ++size) {
                            const std::vector<std::uint8_t> permutation =
                                makePermutation(passwordBytes, size);
                            std::copy(permutation.begin(), permutation.end(),
                                      image->cryptoTables_[size].begin());
                        }
                        std::vector<std::uint8_t> passwordKey(encryptedKey,
                                                             encryptedKey + sizeof(encryptedKey));
                        transformBlock(passwordKey.data(), passwordKey.size(),
                                       makePermutation(passwordBytes, passwordKey.size()).data());
                        if (crc32(passwordKey.data(), passwordKey.size()) != passwordCrc) {
                            image->fail("Incorrect DAA password");
                        }
                    }
                }

                if (image->error_.empty()) {
                    const std::uint64_t chunkCount = (imageSize - 1) / kDaaChunkSize + 1;
                    const std::uint64_t tableSize = dataOffset - tableOffset;
                    if (chunkCount > std::numeric_limits<std::size_t>::max() ||
                        chunkCount > tableSize / 3 || tableSize != chunkCount * 3 ||
                        tableSize > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) {
                        image->fail("Invalid DAA 1.0 chunk table size");
                    } else {
                        std::vector<std::uint8_t> table(static_cast<std::size_t>(tableSize));
                        if (!table.empty() && !readExact(parts[0], tableOffset, table.data(),
                                                         static_cast<int>(table.size()))) {
                            image->fail("Truncated DAA chunk table");
                        } else {
                            std::uint64_t storedTotal = 0;
                            image->chunks_.reserve(static_cast<std::size_t>(chunkCount));
                            for (std::size_t i = 0; i < static_cast<std::size_t>(chunkCount); ++i) {
                                const std::uint8_t* entry = table.data() + i * 3;
                                const std::uint32_t storedSize =
                                    (std::uint32_t(entry[0]) << 16) |
                                    (std::uint32_t(entry[2]) << 8) | entry[1];
                                const std::uint64_t outputOffset =
                                    static_cast<std::uint64_t>(i) * kDaaChunkSize;
                                const std::uint32_t outputSize = static_cast<std::uint32_t>(
                                    std::min<std::uint64_t>(kDaaChunkSize, imageSize - outputOffset));
                                if (storedSize == 0 || storedSize > kMaxStoredChunk ||
                                    storedSize > std::numeric_limits<std::uint64_t>::max() - storedTotal) {
                                    image->fail("Invalid DAA compressed chunk size");
                                    break;
                                }
                                Chunk chunk;
                                chunk.storedSize = storedSize;
                                chunk.outputSize = outputSize;
                                chunk.dataOffset = static_cast<std::int64_t>(storedTotal);
                                image->chunks_.push_back(chunk);
                                storedTotal += storedSize;
                            }

                            if (image->error_.empty()) {
                                std::vector<DaaDataStore::Segment> segments;
                                std::int64_t dataCapacity = 0;
                                for (std::size_t i = 0; i < parts.size(); ++i) {
                                    if (!parts[i] || !parts[i]->validate()) {
                                        image->fail("Missing or unreadable DAA volume");
                                        break;
                                    }
                                    std::int64_t begin = dataOffset;
                                    if (i != 0) {
                                        std::uint8_t volumeHeader[kHeaderSize];
                                        if (parts[i]->capacity() < static_cast<std::int64_t>(kVolumeHeaderSize) ||
                                            !readExact(parts[i], 0, volumeHeader, static_cast<int>(kHeaderSize)) ||
                                            !hasPrefix(volumeHeader, "DAA VOL", 7) ||
                                            readLe32(volumeHeader + 0x10) != kVolumeHeaderSize) {
                                            image->fail("Invalid DAA continuation volume");
                                            break;
                                        }
                                        const std::uint32_t ordinal = readLe32(volumeHeader + 0x38);
                                        if (ordinal != 0 && ordinal != i) {
                                            image->fail("DAA continuation volume order mismatch");
                                            break;
                                        }
                                        begin = kVolumeHeaderSize;
                                    }
                                    const std::int64_t length = parts[i]->capacity() - begin;
                                    if (length < 0 || length >
                                            std::numeric_limits<std::int64_t>::max() - dataCapacity) {
                                        image->fail("Invalid DAA volume data length");
                                        break;
                                    }
                                    dataCapacity += length;
                                    segments.push_back(DaaDataStore::Segment{
                                        parts[i], begin, length, dataCapacity});
                                }
                                if (image->error_.empty() &&
                                    (parts.size() > 1) != hasSplitRecord) {
                                    image->fail("DAA split metadata does not match the supplied volumes");
                                }
                                if (image->error_.empty() && storedTotal !=
                                        static_cast<std::uint64_t>(dataCapacity)) {
                                    image->fail(parts.size() == 1
                                        ? "DAA compressed data length does not match its chunk table"
                                        : "DAA volume set is incomplete or has trailing data");
                                }
                                if (image->error_.empty() && declaredFileSize != 0) {
                                    const std::uint64_t continuationHeaders =
                                        std::uint64_t(parts.size() - 1) * kVolumeHeaderSize;
                                    if (declaredFileSize < dataOffset + continuationHeaders ||
                                        declaredFileSize - dataOffset - continuationHeaders != storedTotal) {
                                        image->fail("DAA declared size does not match its volumes");
                                    }
                                }
                                if (image->error_.empty()) {
                                    image->source_ = std::make_shared<DaaDataStore>(
                                        std::move(segments), dataCapacity);
                                    std::int64_t dataOffsetInStream = 0;
                                    for (Chunk& chunk : image->chunks_) {
                                        chunk.dataOffset = dataOffsetInStream;
                                        dataOffsetInStream += chunk.storedSize;
                                    }
                                    image->imageSize_ = static_cast<std::int64_t>(imageSize);
                                    image->valid_ = true;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (error) *error = image->error_;
    return image;
}

bool DaaImageStore::hasSignature(const IByteStore& source)
{
    std::uint8_t signature[3];
    return source.capacity() >= 3 &&
           source.readExactlyChecked(0, signature, sizeof(signature)) &&
           std::memcmp(signature, "DAA", sizeof(signature)) == 0;
}

bool DaaImageStore::fail(const std::string& message)
{
    valid_ = false;
    error_ = message;
    return false;
}

bool DaaImageStore::loadChunkLocked(std::size_t index) const
{
    if (cache_.find(index) != cache_.end()) return true;
    if (index >= chunks_.size()) return false;

    const Chunk& chunk = chunks_[index];
    std::vector<std::uint8_t> input(chunk.storedSize);
    if (!source_->readExactlyChecked(chunk.dataOffset, input.data(),
                                     static_cast<int>(input.size()))) return false;
    if (!cryptoTables_.empty()) {
        std::size_t offset = 0;
        while (input.size() - offset >= 128) {
            transformBlock(input.data() + offset, 128, cryptoTables_[128].data());
            offset += 128;
        }
        if (offset < input.size())
            transformBlock(input.data() + offset, input.size() - offset,
                           cryptoTables_[input.size() - offset].data());
    }
    std::vector<std::uint8_t> output(chunk.outputSize);
    if (!compression::inflateRawExactToBuffer(input.data(), input.size(),
                                               chunk.outputSize, output.data())) return false;
    cache_[index] = std::move(output);
    if (cache_.size() > 4) {
        std::map<std::size_t, std::vector<std::uint8_t> >::iterator victim = cache_.begin();
        if (victim->first == index) ++victim;
        if (victim != cache_.end()) cache_.erase(victim);
    }
    return true;
}

int DaaImageStore::read(std::int64_t pos, std::uint8_t* dst, int count) const
{
    if (!valid_ || !dst || count <= 0 || pos < 0 || pos >= imageSize_) return 0;
    const std::int64_t available = imageSize_ - pos;
    const int wanted = static_cast<int>(std::min<std::int64_t>(count, available));
    int copied = 0;
    while (copied < wanted) {
        const std::int64_t absolute = pos + copied;
        const std::size_t index = static_cast<std::size_t>(absolute / kDaaChunkSize);
        const std::size_t offset = static_cast<std::size_t>(absolute % kDaaChunkSize);
        std::lock_guard<std::mutex> lock(cacheMutex_);
        if (!loadChunkLocked(index)) return copied;
        const std::vector<std::uint8_t>& chunk = cache_[index];
        const std::size_t amount = std::min<std::size_t>(
            static_cast<std::size_t>(wanted - copied), chunk.size() - offset);
        std::copy(chunk.begin() + static_cast<std::ptrdiff_t>(offset),
                  chunk.begin() + static_cast<std::ptrdiff_t>(offset + amount), dst + copied);
        copied += static_cast<int>(amount);
    }
    return copied;
}

}  // namespace fs
}  // namespace peare

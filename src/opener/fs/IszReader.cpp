#include "IszReader.h"

#include "../compression/peare/Bzip2Decoder.h"
#include "../modules/DeflateDecoder.h"
#include "../compression/Crc32.h"
#include "../../common/compression/AesInitialization.h"
#include "../compression/third_party/lzma/Aes.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>

namespace peare {
namespace fs {
namespace {

const std::uint8_t kTableMask[4] = {0xB6, 0x8C, 0xA5, 0xDE};
const std::uint32_t kMaxChunks = 1U << 20;
const std::uint32_t kMaxBlockSize = 64U * 1024U * 1024U;

std::uint16_t le16(const std::uint8_t* p)
{
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t le32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::int64_t leSigned64(const std::uint8_t* p)
{
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i) value |= std::uint64_t(p[i]) << (i * 8);
    if (value <= std::uint64_t(std::numeric_limits<std::int64_t>::max()))
        return static_cast<std::int64_t>(value);
    return -1;
}

bool readExact(const IByteStore& source, std::int64_t offset,
               std::uint8_t* output, std::size_t length)
{
    if (offset < 0 || length > std::size_t(std::numeric_limits<int>::max()) ||
        offset > source.capacity() ||
        static_cast<std::int64_t>(length) > source.capacity() - offset)
        return false;
    return length == 0 || source.readExactlyChecked(offset, output, static_cast<int>(length));
}

bool parseSegments(const IByteStore& source, std::uint32_t offset,
                   std::vector<IszImageStore::Segment>* segments, std::string* error)
{
    if (!segments || offset == 0) return false;
    segments->clear();
    for (std::size_t i = 0; i < 100; ++i) {
        std::uint8_t entry[24];
        const std::int64_t at = std::int64_t(offset) + std::int64_t(i * sizeof(entry));
        if (!readExact(source, at, entry, sizeof(entry))) {
            if (error) *error = "Truncated ISZ segment table";
            return false;
        }
        for (std::size_t byte = 0; byte < sizeof(entry); ++byte)
            entry[byte] ^= kTableMask[byte % 4];
        IszImageStore::Segment segment;
        segment.declaredSize = leSigned64(entry);
        segment.chunkCount = le32(entry + 8);
        segment.firstChunk = le32(entry + 12);
        segment.chunkOffset = le32(entry + 16);
        segment.leftSize = le32(entry + 20);
        if (segment.declaredSize == 0) return true;
        if (segment.declaredSize < 0) {
            if (error) *error = "Invalid ISZ segment table entry";
            return false;
        }
        segments->push_back(segment);
    }
    if (error) *error = "ISZ segment table exceeds the 99-segment limit";
    return false;
}

std::uint32_t crcUpdate(std::uint32_t crc, const std::uint8_t* data, std::size_t size)
{
    const auto& table = compression::crc32Table();
    while (size--)
        crc = (crc >> 8) ^ table[0][(crc ^ *data++) & 0xFFU];
    return crc;
}

}  // namespace

bool IszImageStore::hasSignature(const IByteStore& source)
{
    std::uint8_t signature[4];
    return readExact(source, 0, signature, sizeof(signature)) &&
           std::memcmp(signature, "IsZ!", sizeof(signature)) == 0;
}

bool IszImageStore::segmentNumber(const IByteStore& source, std::uint8_t* number,
                                  std::string* error)
{
    std::uint8_t header[48];
    if (!number || !readExact(source, 0, header, sizeof(header)) ||
        std::memcmp(header, "IsZ!", 4) != 0 ||
        (header[4] != 48 && header[4] != 64) || header[5] != 1) {
        if (error) *error = "Invalid ISZ segment header";
        return false;
    }
    *number = header[34];
    return true;
}

bool IszImageStore::segmentCount(const IByteStore& source, std::size_t* count,
                                 std::string* error)
{
    if (!count) return false;
    std::uint8_t header[48];
    if (!readExact(source, 0, header, sizeof(header)) ||
        std::memcmp(header, "IsZ!", 4) != 0 ||
        (header[4] != 48 && header[4] != 64) || header[5] != 1 || header[34] != 0) {
        if (error) *error = "Invalid ISZ header";
        return false;
    }
    const std::uint32_t tableOffset = le32(header + 39);
    if (tableOffset == 0) {
        *count = 1;
        return true;
    }
    std::vector<Segment> entries;
    if (!parseSegments(source, tableOffset, &entries, error)) return false;
    *count = entries.size();
    return !entries.empty();
}

std::shared_ptr<IszImageStore> IszImageStore::open(
    const std::vector<ByteStorePtr>& segments, const std::string& password,
    std::string* error)
{
    auto image = std::shared_ptr<IszImageStore>(new IszImageStore());
    if (segments.empty() || !segments[0]) {
        image->fail("No ISZ source segment was supplied");
        if (error) *error = image->error_;
        return image;
    }
    image->source_ = segments[0];

    std::uint8_t header[64] = {};
    if (!readExact(*image->source_, 0, header, 48) ||
        std::memcmp(header, "IsZ!", 4) != 0) {
        image->fail("Invalid ISZ signature or truncated header");
    } else if (header[4] != 48 && header[4] != 64) {
        image->fail("Unsupported ISZ header size");
    } else if (header[5] != 1) {
        image->fail("Unsupported ISZ format version");
    } else if (header[34] != 0) {
        image->fail("Open the first ISZ segment, not a continuation segment");
    } else if (header[16] == 1 || header[16] > 4) {
        image->fail("Unsupported ISZ encryption mode");
    } else if (header[16] != 0 && password.empty()) {
        image->fail("A password is required for this ISZ image");
    } else {
        const std::uint32_t sectorSize = le16(header + 10);
        const std::uint32_t sectorCount = le32(header + 12);
        image->blockSize_ = le32(header + 29);
        const std::uint8_t pointerSize = header[33];
        const std::uint32_t chunkCount = le32(header + 25);
        const std::uint32_t chunkTableOffset = le32(header + 35);
        const std::uint32_t segmentTableOffset = le32(header + 39);
        const std::uint32_t dataOffset = le32(header + 43);
        const std::uint32_t serial = le32(header + 6);
        const std::int64_t segmentSize = leSigned64(header + 17);

        image->encryptionMode_ = header[16];
        if (image->encryptionMode_ >= 2) {
            const std::size_t keySize = 16U + (image->encryptionMode_ - 2U) * 8U;
            image->encryptionKey_.assign(keySize, 0);
            std::copy(password.begin(), password.begin() +
                      std::min(password.size(), keySize), image->encryptionKey_.begin());
        }

        if (sectorSize == 0 || sectorCount == 0 ||
            sectorCount > std::uint64_t(std::numeric_limits<std::int64_t>::max()) / sectorSize) {
            image->fail("Invalid ISZ image geometry");
        } else if (image->blockSize_ == 0 || image->blockSize_ > kMaxBlockSize) {
            image->fail("ISZ chunk size exceeds the supported safety limit");
        } else if (header[4] == 64 && !readExact(*image->source_, 48, header + 48, 16)) {
            image->fail("Truncated extended ISZ header");
        } else {
            image->imageSize_ = std::int64_t(sectorSize) * sectorCount;
            if (header[4] == 64) {
                image->expectedImageCrc_ = le32(header + 48);
                image->hasImageCrc_ = true;
            }

            std::vector<Segment> segmentEntries;
            if (segmentTableOffset != 0 &&
                !parseSegments(*image->source_, segmentTableOffset, &segmentEntries,
                               &image->error_)) {
                image->valid_ = false;
            } else if (segmentTableOffset != 0 && segmentEntries.size() != segments.size()) {
                image->fail("The ISZ segment set is incomplete or contains extra files");
            } else if (segmentEntries.empty() && segments.size() != 1) {
                image->fail("An unsegmented ISZ image must have exactly one source");
            } else if (chunkTableOffset == 0 && chunkCount != 0) {
                image->fail("ISZ header declares chunks but has no chunk table");
            } else if (chunkTableOffset != 0 && (chunkCount == 0 || pointerSize == 0 || pointerSize > 4 ||
                       chunkCount > kMaxChunks)) {
                image->fail("Invalid ISZ chunk table dimensions");
            } else if (dataOffset >= std::uint64_t(image->source_->capacity())) {
                image->fail("ISZ data offset is outside the first segment");
            } else {
                std::vector<ByteStorePtr> dataRegions;
                if (segmentEntries.empty()) {
                    dataRegions.push_back(std::make_shared<SubStore>(
                        image->source_, dataOffset, image->source_->capacity() - dataOffset));
                } else {
                    std::uint32_t expectedFirst = 0;
                    std::uint32_t previousLeft = 0;
                    for (std::size_t i = 0; i < segmentEntries.size(); ++i) {
                        const Segment& segment = segmentEntries[i];
                        if (!segments[i] || segment.firstChunk != expectedFirst ||
                            segment.chunkCount > chunkCount - std::min(chunkCount, expectedFirst)) {
                            image->fail("Inconsistent ISZ segment chunk ranges");
                            break;
                        }
                        expectedFirst += segment.chunkCount;
                        const std::int64_t actualSize = segments[i]->capacity();
                        if (segment.declaredSize > actualSize) {
                            image->fail("An ISZ segment is truncated");
                            break;
                        }
                        std::uint8_t segmentHeader[48];
                        if (!readExact(*segments[i], 0, segmentHeader, sizeof(segmentHeader)) ||
                            std::memcmp(segmentHeader, "IsZ!", 4) != 0 ||
                            le32(segmentHeader + 6) != serial || segmentHeader[34] != i) {
                            image->fail("ISZ segment identity does not match the first segment");
                            break;
                        }
                        const std::int64_t start = i == 0
                            ? (segment.chunkOffset == 0 ? dataOffset : segment.chunkOffset)
                            : std::int64_t(segment.chunkOffset) - previousLeft;
                        if (start < 0 || start > segment.declaredSize) {
                            image->fail("Invalid ISZ segment data offset");
                            break;
                        }
                        dataRegions.push_back(std::make_shared<SubStore>(
                            segments[i], start, segment.declaredSize - start));
                        previousLeft = segment.leftSize;
                    }
                    if (image->error_.empty() && chunkTableOffset != 0 &&
                        expectedFirst != chunkCount)
                        image->fail("ISZ segment table does not cover every chunk");
                }

                if (image->error_.empty()) {
                    image->chunkData_ = std::make_shared<ConcatStore>(std::move(dataRegions));
                    if (chunkTableOffset == 0) {
                        const std::uint64_t implicitCount =
                            (std::uint64_t(image->imageSize_) + image->blockSize_ - 1) /
                            image->blockSize_;
                        if (implicitCount > kMaxChunks) {
                            image->fail("ISZ image requires too many implicit chunks");
                        } else {
                            image->chunks_.reserve(static_cast<std::size_t>(implicitCount));
                            std::int64_t dataPosition = 0;
                            std::int64_t remaining = image->imageSize_;
                            while (remaining > 0) {
                                const std::uint32_t output = static_cast<std::uint32_t>(
                                    std::min<std::int64_t>(image->blockSize_, remaining));
                                image->chunks_.push_back(Chunk{1, output, output, dataPosition});
                                dataPosition += output;
                                remaining -= output;
                            }
                        }
                    } else {
                        const std::uint64_t tableBytes = std::uint64_t(chunkCount) * pointerSize;
                        if (tableBytes > std::uint64_t(image->source_->capacity()) ||
                            tableBytes > std::uint64_t(std::numeric_limits<int>::max()) ||
                            chunkTableOffset > std::uint64_t(image->source_->capacity()) - tableBytes) {
                            image->fail("ISZ chunk table exceeds the first segment");
                        } else {
                            std::vector<std::uint8_t> table(static_cast<std::size_t>(tableBytes));
                            if (!readExact(*image->source_, chunkTableOffset, table.data(), table.size())) {
                                image->fail("Truncated ISZ chunk table");
                            } else {
                                for (std::size_t i = 0; i < table.size(); ++i)
                                    table[i] ^= kTableMask[i % 4];
                                image->chunks_.reserve(chunkCount);
                                std::int64_t dataPosition = 0;
                                std::int64_t remaining = image->imageSize_;
                                for (std::uint32_t i = 0; i < chunkCount && image->error_.empty(); ++i) {
                                    const std::size_t tableOffset = std::size_t(i) * pointerSize;
                                    std::uint64_t raw = 0;
                                    for (std::uint8_t j = 0; j < pointerSize; ++j)
                                        raw |= std::uint64_t(table[tableOffset + j]) << (8 * j);
                                    const unsigned typeShift = unsigned(pointerSize) * 8 - 2;
                                    const std::uint8_t type = static_cast<std::uint8_t>(raw >> typeShift);
                                    const std::uint32_t stored = static_cast<std::uint32_t>(
                                        raw & ((std::uint64_t(1) << typeShift) - 1));
                                    const std::uint32_t output = type == 0 && stored != 0
                                        ? stored
                                        : static_cast<std::uint32_t>(
                                            std::min<std::int64_t>(image->blockSize_, remaining));
                                    if (remaining <= 0 || stored > image->blockSize_ ||
                                        output > static_cast<std::uint64_t>(remaining) || type > 3) {
                                        image->fail("Invalid ISZ chunk entry");
                                        break;
                                    }
                                    const std::uint32_t consumed = type == 0 ? 0 : stored;
                                    if ((type == 1 && stored != output) ||
                                        (type != 0 && stored == 0)) {
                                        image->fail("Invalid stored length in ISZ chunk entry");
                                        break;
                                    }
                                    image->chunks_.push_back(Chunk{
                                        static_cast<std::uint8_t>(type), stored, output, dataPosition});
                                    dataPosition += consumed;
                                    remaining -= output;
                                }
                                if (image->error_.empty() && remaining != 0)
                                    image->fail("ISZ chunk table does not cover the image size");
                                if (image->error_.empty() && dataPosition > image->chunkData_->capacity())
                                    image->fail("ISZ compressed data is truncated");
                            }
                        }
                    }
                }
            }
        }
    }

    if (image->error_.empty()) image->valid_ = true;
    if (error) *error = image->error_;
    return image;
}

bool IszImageStore::fail(const std::string& message)
{
    valid_ = false;
    error_ = message;
    return false;
}

bool IszImageStore::loadChunkLocked(std::size_t index) const
{
    if (cache_.find(index) != cache_.end()) return true;
    if (!valid_ || index >= chunks_.size()) return false;
    const Chunk& chunk = chunks_[index];
    std::vector<std::uint8_t> decoded;
    if (chunk.type == 0) {
        decoded.assign(chunk.outputSize, 0);
    } else {
        std::vector<std::uint8_t> input(chunk.storedSize);
        if (!readExact(*chunkData_, chunk.dataOffset, input.data(), input.size())) return false;
        if (encryptionMode_ >= 2) {
            if (encryptionKey_.empty()) return false;
            compression::initializeAesTables();
            if (!g_AesCbc_Decode) return false;
            alignas(16) UInt32 state[AES_NUM_IVMRK_WORDS] = {};
            Aes_SetKey_Dec(state + 4, encryptionKey_.data(),
                           static_cast<unsigned>(encryptionKey_.size()));
            std::uint8_t zeroIv[AES_BLOCK_SIZE] = {};
            const std::size_t encryptedSize = input.size() & ~(AES_BLOCK_SIZE - 1U);
            for (std::size_t offset = 0; offset < encryptedSize; offset += AES_BLOCK_SIZE) {
                AesCbc_Init(state, zeroIv);
                g_AesCbc_Decode(state, input.data() + offset, 1);
            }
        }
        if (chunk.type == 1) {
            decoded = std::move(input);
        } else if (chunk.type == 2) {
            if (!compression::inflateZlibExact(input, chunk.outputSize, &decoded)) return false;
        } else if (chunk.type == 3) {
            if (input.size() < 4 || input[0] != 'I' || input[1] != 'S' || input[2] != 'z')
                return false;
            input[0] = 'B';
            input[1] = 'Z';
            input[2] = 'h';
            if (!compression::decompressBzip2(input.data(), input.size(), chunk.outputSize,
                                               false, &decoded)) return false;
        } else {
            return false;
        }
        if (decoded.size() != chunk.outputSize) return false;
    }
    cache_[index] = std::move(decoded);
    if (cache_.size() > 4) {
        for (std::size_t tries = 0; tries < chunks_.size(); ++tries) {
            const std::size_t candidate = nextEviction_++ % chunks_.size();
            if (candidate != index) {
                cache_.erase(candidate);
                break;
            }
        }
    }
    return true;
}

int IszImageStore::read(std::int64_t pos, std::uint8_t* dst, int count) const
{
    if (!valid_ || !dst || pos < 0 || count <= 0 || pos >= imageSize_) return 0;
    const int wanted = static_cast<int>(std::min<std::int64_t>(imageSize_ - pos, count));
    int copied = 0;
    while (copied < wanted) {
        const std::int64_t at = pos + copied;
        const std::size_t index = static_cast<std::size_t>(at / blockSize_);
        const std::size_t inChunk = static_cast<std::size_t>(at % blockSize_);
        std::lock_guard<std::mutex> lock(cacheMutex_);
        if (!loadChunkLocked(index)) return copied;
        const std::vector<std::uint8_t>& chunk = cache_[index];
        if (inChunk >= chunk.size()) return copied;
        const std::size_t amount = std::min<std::size_t>(
            chunk.size() - inChunk, static_cast<std::size_t>(wanted - copied));
        std::copy(chunk.begin() + static_cast<std::ptrdiff_t>(inChunk),
                  chunk.begin() + static_cast<std::ptrdiff_t>(inChunk + amount), dst + copied);
        copied += static_cast<int>(amount);
    }
    return copied;
}

bool IszImageStore::validate() const
{
    std::call_once(validationOnce_, [this] {
        if (!valid_ || !chunkData_) return;
        std::uint32_t imageCrc = 0xFFFFFFFFU;
        std::vector<std::uint8_t> buffer(1024 * 1024);
        std::int64_t position = 0;
        while (position < imageSize_) {
            const int request = static_cast<int>(std::min<std::int64_t>(
                buffer.size(), imageSize_ - position));
            const int got = read(position, buffer.data(), request);
            if (got != request) return;
            imageCrc = crcUpdate(imageCrc, buffer.data(), static_cast<std::size_t>(got));
            position += got;
        }
        if (hasImageCrc_ && imageCrc != expectedImageCrc_) return;
        validationResult_ = true;
    });
    return validationResult_;
}

}  // namespace fs
}  // namespace peare

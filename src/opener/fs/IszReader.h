#pragma once

#include "DiscStore.h"

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace peare {
namespace fs {

class IszImageStore final : public IByteStore {
public:
    struct Segment {
        std::int64_t declaredSize = 0;
        std::uint32_t chunkCount = 0;
        std::uint32_t firstChunk = 0;
        std::uint32_t chunkOffset = 0;
        std::uint32_t leftSize = 0;
    };

    static std::shared_ptr<IszImageStore> open(
        const std::vector<ByteStorePtr>& segments, const std::string& password,
        std::string* error);
    static bool hasSignature(const IByteStore& source);
    static bool segmentNumber(const IByteStore& source, std::uint8_t* number,
                              std::string* error);
    static bool segmentCount(const IByteStore& source, std::size_t* count,
                             std::string* error);

    std::int64_t capacity() const override { return imageSize_; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override;
    bool validate() const override;

    bool valid() const { return valid_; }
    const std::string& error() const { return error_; }

private:
    struct Chunk {
        std::uint8_t type = 0;
        std::uint32_t storedSize = 0;
        std::uint32_t outputSize = 0;
        std::int64_t dataOffset = 0;

        Chunk() = default;
        Chunk(std::uint8_t chunkType, std::uint32_t stored,
              std::uint32_t output, std::int64_t offset)
            : type(chunkType), storedSize(stored), outputSize(output), dataOffset(offset) {}
    };

    bool loadChunkLocked(std::size_t index) const;
    bool fail(const std::string& message);

    ByteStorePtr source_;
    ByteStorePtr chunkData_;
    std::vector<Chunk> chunks_;
    std::int64_t imageSize_ = 0;
    std::uint32_t blockSize_ = 0;
    std::uint32_t expectedImageCrc_ = 0;
    bool hasImageCrc_ = false;
    std::uint8_t encryptionMode_ = 0;
    std::vector<std::uint8_t> encryptionKey_;
    bool valid_ = false;
    std::string error_;

    mutable std::mutex cacheMutex_;
    mutable std::map<std::size_t, std::vector<std::uint8_t> > cache_;
    mutable std::size_t nextEviction_ = 0;
    mutable std::once_flag validationOnce_;
    mutable bool validationResult_ = false;
};

}  // namespace fs
}  // namespace peare

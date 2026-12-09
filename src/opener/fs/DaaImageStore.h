#pragma once

#include "DiscStore.h"

#include <array>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace peare {
namespace fs {

class DaaImageStore final : public IByteStore {
public:
    static std::shared_ptr<DaaImageStore> open(const ByteStorePtr& source,
                                               const std::string& password,
                                               std::string* error);
    static std::shared_ptr<DaaImageStore> open(
        const std::vector<ByteStorePtr>& parts, const std::string& password,
        std::string* error);
    static bool hasSignature(const IByteStore& source);

    std::int64_t capacity() const override { return imageSize_; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override;
    bool validate() const override { return valid_; }
    bool valid() const { return valid_; }
    const std::string& error() const { return error_; }

private:
    struct Chunk {
        std::uint32_t storedSize = 0;
        std::uint32_t outputSize = 0;
        std::int64_t dataOffset = 0;
    };

    bool loadChunkLocked(std::size_t index) const;
    bool fail(const std::string& message);

    ByteStorePtr source_;
    std::vector<Chunk> chunks_;
    std::vector<std::array<std::uint8_t, 256> > cryptoTables_;
    std::int64_t imageSize_ = 0;
    bool valid_ = false;
    std::string error_;
    mutable std::mutex cacheMutex_;
    mutable std::map<std::size_t, std::vector<std::uint8_t> > cache_;
};

}  // namespace fs
}  // namespace peare

#include "DaxReader.h"
#include "../../common/compression/DeflateDecoder.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <mutex>

namespace peare {
namespace fs {
namespace {

const std::size_t kFrameSize = 8192;

std::uint16_t le16(const std::uint8_t* p) {
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

struct Frame {
    std::uint32_t offset;
    std::uint16_t length;
    bool plain;
};

class DaxStore final : public IByteStore {
public:
    DaxStore(ByteStorePtr file, std::uint32_t size, std::vector<Frame> frames)
        : file_(std::move(file)), size_(size), frames_(std::move(frames)) {}

    std::int64_t capacity() const override { return size_; }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || pos >= size_) return 0;
        const int wanted = int(std::min<std::int64_t>(count, size_ - pos));
        int done = 0;
        std::lock_guard<std::mutex> lock(mutex_);
        while (done < wanted) {
            const std::size_t at = std::size_t(pos + done);
            const std::size_t index = at / kFrameSize;
            const std::size_t within = at % kFrameSize;
            if (cached_ != index && !load(index)) break;
            if (within >= cache_.size()) break;
            const std::size_t n = std::min<std::size_t>(wanted - done, cache_.size() - within);
            std::memcpy(dst + done, cache_.data() + within, n);
            done += int(n);
        }
        return done;
    }

private:
    bool load(std::size_t index) const {
        if (index >= frames_.size()) return false;
        const Frame& frame = frames_[index];
        const std::size_t expected = std::min<std::size_t>(kFrameSize, size_ - index * kFrameSize);
        std::vector<std::uint8_t> input(frame.length), decoded;
        if (!file_->readExactlyChecked(frame.offset, input.data(), int(input.size()))) return false;
        if (frame.plain) {
            if (input.size() < expected) return false;
            decoded.swap(input);
        } else if (!compression::inflateZlib(input, kFrameSize, &decoded) ||
                   (decoded.size() != expected && decoded.size() != kFrameSize)) {
            return false;
        }
        decoded.resize(expected);
        cache_.swap(decoded);
        cached_ = index;
        return true;
    }

    ByteStorePtr file_;
    std::uint32_t size_;
    std::vector<Frame> frames_;
    mutable std::mutex mutex_;
    mutable std::size_t cached_ = std::numeric_limits<std::size_t>::max();
    mutable std::vector<std::uint8_t> cache_;
};

}  // namespace

ByteStorePtr openDax(const ByteStorePtr& source, std::string* error) {
    const auto fail = [error]() -> ByteStorePtr {
        if (error) *error = "Invalid or unsupported DAX header or frame table";
        return nullptr;
    };
    std::uint8_t header[32];
    if (!source || !source->readExactlyChecked(0, header, sizeof(header)) ||
        std::memcmp(header, "DAX\0", 4) != 0) return fail();
    const std::uint32_t size = le32(header + 4);
    const std::uint32_t version = le32(header + 8);
    const std::uint32_t areas = version == 1 ? le32(header + 12) : 0;
    if (!size || size % 2048 || version > 1) return fail();
    const std::uint32_t count = 1 + (size - 1) / kFrameSize;
    const std::uint64_t tableSize = std::uint64_t(count) * 6 + std::uint64_t(areas) * 8;
    const std::int64_t fileSize = source->capacity();
    if (fileSize < 32 || areas > count || tableSize > std::uint64_t(fileSize - 32)) return fail();
    std::vector<std::uint8_t> table(static_cast<std::size_t>(tableSize));
    if (!source->readExactlyChecked(32, table.data(), int(table.size()))) return fail();
    std::vector<Frame> frames;
    frames.reserve(count);
    const std::uint64_t dataStart = 32 + tableSize;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t offset = le32(table.data() + std::size_t(i) * 4);
        const std::uint16_t length = le16(table.data() + std::size_t(count) * 4 + std::size_t(i) * 2);
        if (!length || offset < dataStart || std::uint64_t(offset) + length > std::uint64_t(fileSize)) return fail();
        frames.push_back(Frame{offset, length, false});
    }
    const std::uint8_t* area = table.data() + std::size_t(count) * 6;
    for (std::uint32_t i = 0; i < areas; ++i, area += 8) {
        const std::uint32_t first = le32(area), length = le32(area + 4);
        if (!length || first >= count || length > count - first) return fail();
        for (std::uint32_t j = first; j < first + length; ++j) {
            if (frames[j].plain) return fail();
            const std::size_t expected = std::min<std::size_t>(kFrameSize, size - std::size_t(j) * kFrameSize);
            if (frames[j].length < expected) return fail();
            frames[j].plain = true;
        }
    }
    if (error) error->clear();
    return std::make_shared<DaxStore>(source, size, std::move(frames));
}

}  // namespace fs
}  // namespace peare

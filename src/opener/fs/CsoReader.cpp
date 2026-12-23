#include "CsoReader.h"
#include "../../common/compression/DeflateDecoder.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <mutex>

namespace peare {
namespace fs {
namespace {

const std::uint32_t kMaxBlock = 256 * 1024;

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

bool lz4Block(const std::vector<std::uint8_t>& input, std::size_t target,
              std::size_t padding, std::vector<std::uint8_t>* output) {
    output->clear();
    std::size_t pos = 0;
    const auto length = [&](std::size_t initial, std::size_t* result) {
        std::size_t n = initial;
        if (initial == 15) {
            unsigned extra;
            do {
                if (pos == input.size()) return false;
                extra = input[pos++];
                if (extra > target || n > target - extra) return false;
                n += extra;
            } while (extra == 255);
        }
        *result = n;
        return true;
    };
    while (pos < input.size()) {
        const unsigned token = input[pos++];
        std::size_t literals = 0;
        if (!length(token >> 4, &literals) || literals > input.size() - pos ||
            literals > target - output->size()) return false;
        output->insert(output->end(), input.begin() + std::ptrdiff_t(pos),
                       input.begin() + std::ptrdiff_t(pos + literals));
        pos += literals;
        if (output->size() == target) return input.size() - pos <= padding;
        if (input.size() - pos < 2) return false;
        const std::size_t distance = input[pos] | (std::size_t(input[pos + 1]) << 8);
        pos += 2;
        std::size_t match = 0;
        if (!distance || distance > output->size() || !length(token & 15, &match) ||
            match > target - output->size() || target - output->size() - match < 4) return false;
        match += 4;
        for (std::size_t i = 0; i < match; ++i)
            output->push_back((*output)[output->size() - distance]);
    }
    return false;
}

class CsoStore final : public IByteStore {
public:
    CsoStore(ByteStorePtr file, std::int64_t size, std::uint32_t block, unsigned shift,
             unsigned version, bool zso, std::vector<std::uint32_t> index)
        : file_(std::move(file)), size_(size), block_(block), shift_(shift),
          version_(version), zso_(zso), index_(std::move(index)) {}

    std::int64_t capacity() const override { return size_; }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || pos >= size_) return 0;
        const int wanted = int(std::min<std::int64_t>(count, size_ - pos));
        int done = 0;
        std::lock_guard<std::mutex> lock(mutex_);
        while (done < wanted) {
            const std::int64_t at = pos + done;
            const std::size_t i = std::size_t(at / block_);
            const std::size_t within = std::size_t(at % block_);
            if (cached_ != i && !load(i)) break;
            if (within >= cache_.size()) break;
            const std::size_t n = std::min<std::size_t>(wanted - done, cache_.size() - within);
            std::memcpy(dst + done, cache_.data() + within, n);
            done += int(n);
        }
        return done;
    }

private:
    bool load(std::size_t i) const {
        if (i + 1 >= index_.size()) return false;
        const std::uint32_t entry = index_[i];
        const std::uint64_t start = std::uint64_t(entry & 0x7fffffffU) << shift_;
        const std::uint64_t end = std::uint64_t(index_[i + 1] & 0x7fffffffU) << shift_;
        const std::size_t expected = std::size_t(std::min<std::int64_t>(
            block_, size_ - std::int64_t(i) * block_));
        const std::uint64_t span = end - start;
        const bool plain = version_ == 2 ? span >= block_ : (entry & 0x80000000U) != 0;
        const bool lz4 = zso_ || (version_ == 2 && (entry & 0x80000000U));
        std::vector<std::uint8_t> decoded;
        if (plain) {
            if (span < expected) return false;
            decoded.resize(expected);
            if (!file_->readExactlyChecked(std::int64_t(start), decoded.data(), int(expected))) return false;
        } else {
            const std::uint64_t alignment = UINT64_C(1) << shift_;
            const std::uint64_t maxInput = std::uint64_t(block_) + block_ / 255 + 65536;
            const std::size_t bytes = std::size_t(std::min(span, maxInput));
            std::vector<std::uint8_t> input(bytes);
            if (!bytes || !file_->readExactlyChecked(std::int64_t(start), input.data(), int(bytes))) return false;
            bool ok = false;
            if (lz4) {
                const std::size_t pad = std::size_t(std::min<std::uint64_t>(alignment - 1, bytes));
                ok = lz4Block(input, block_, pad, &decoded);
                if (!ok && expected != block_) ok = lz4Block(input, expected, pad, &decoded);
            } else {
                compression::MemoryInflateInput stream(input.data(), input.size());
                ok = compression::inflateRawStream(stream, block_, &decoded);
            }
            if (!ok || (decoded.size() != expected && decoded.size() != block_)) return false;
            decoded.resize(expected);
        }
        cache_.swap(decoded);
        cached_ = i;
        return true;
    }

    ByteStorePtr file_;
    std::int64_t size_;
    std::uint32_t block_;
    unsigned shift_, version_;
    bool zso_;
    std::vector<std::uint32_t> index_;
    mutable std::mutex mutex_;
    mutable std::size_t cached_ = std::numeric_limits<std::size_t>::max();
    mutable std::vector<std::uint8_t> cache_;
};

}  // namespace

ByteStorePtr openCso(const ByteStorePtr& source, std::string* error) {
    const auto fail = [error]() -> ByteStorePtr {
        if (error) *error = "Invalid or unsupported CSO/ZSO header or index";
        return nullptr;
    };
    std::uint8_t h[24];
    if (!source || !source->readExactlyChecked(0, h, sizeof(h))) return fail();
    const bool zso = std::memcmp(h, "ZISO", 4) == 0;
    if (!zso && std::memcmp(h, "CISO", 4) != 0) return fail();
    const std::uint64_t size = std::uint64_t(le32(h + 8)) | (std::uint64_t(le32(h + 12)) << 32);
    const std::uint32_t block = le32(h + 16);
    const unsigned version = h[20], shift = h[21];
    if (!size || size > std::uint64_t(INT64_MAX) || !block || block < 2048 || block > kMaxBlock ||
        (block & (block - 1)) || shift > 31 || (zso ? version != 1 : version > 2) ||
        ((zso || version == 2) && (le32(h + 4) != 24 || h[22] || h[23])) ||
        size % 2048) return fail();
    const std::uint64_t blocks = 1 + (size - 1) / block;
    const std::int64_t fileSize = source->capacity();
    // Keep the index bounded even for sparse or malicious input files.
    if (fileSize < 24 || blocks > 16 * 1024 * 1024 ||
        blocks + 1 > std::uint64_t(fileSize - 24) / 4) return fail();
    std::vector<std::uint32_t> index;
    index.reserve(std::size_t(blocks + 1));
    std::uint64_t previous = 24 + (blocks + 1) * 4;
    std::uint8_t page[65536];
    for (std::uint64_t i = 0; i <= blocks; ++i) {
        const std::size_t slot = std::size_t(i % (sizeof(page) / 4));
        if (!slot) {
            const std::size_t bytes = std::size_t(std::min<std::uint64_t>(
                sizeof(page), (blocks + 1 - i) * 4));
            if (!source->readExactlyChecked(std::int64_t(24 + i * 4), page, int(bytes))) return fail();
        }
        const std::uint32_t entry = le32(page + slot * 4);
        const std::uint64_t offset = std::uint64_t(entry & 0x7fffffffU) << shift;
        if (offset > std::uint64_t(fileSize) || offset < previous || (i && offset == previous) ||
            (i == blocks && version == 2 && (entry & 0x80000000U))) return fail();
        if (i) {
            const std::uint64_t span = offset - previous;
            const std::uint32_t prevEntry = index.back();
            const std::uint64_t needed = std::min<std::uint64_t>(block, size - (i - 1) * block);
            if (version != 2 && (prevEntry & 0x80000000U) && span < needed) return fail();
        }
        index.push_back(entry);
        previous = offset;
    }
    if (error) error->clear();
    return std::make_shared<CsoStore>(source, std::int64_t(size), block, shift,
                                      version, zso, std::move(index));
}

}  // namespace fs
}  // namespace peare

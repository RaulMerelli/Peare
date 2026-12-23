#include "BochsDisk.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <utility>

namespace peare {
namespace fs {
namespace {

std::uint32_t u32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t u64(const std::uint8_t* p) {
    return u32(p) | (std::uint64_t(u32(p + 4)) << 32);
}

bool field(const std::uint8_t* p, std::size_t n, const char* value) {
    const std::size_t len = std::strlen(value);
    return len < n && std::memcmp(p, value, len) == 0 && p[len] == 0;
}

bool powerOfTwo(std::uint64_t n) { return n && !(n & (n - 1)); }

bool contains(const ByteStorePtr& file, std::uint64_t offset, std::uint64_t length) {
    if (!file || file->capacity() < 0) return false;
    const auto size = std::uint64_t(file->capacity());
    return offset <= size && length <= size - offset;
}

class TableReader {
public:
    explicit TableReader(ByteStorePtr file) : file_(std::move(file)) {}

    bool byte(std::uint64_t offset, std::uint8_t* value) const {
        const std::uint64_t page = offset & ~std::uint64_t(4095);
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = pages_.find(page);
        if (it == pages_.end()) {
            if (!contains(file_, page, 1)) return false;
            const int count = int(std::min<std::uint64_t>(4096, file_->capacity() - page));
            std::vector<std::uint8_t> data(count);
            if (!file_->readExactlyChecked(std::int64_t(page), data.data(), count)) return false;
            if (pages_.size() == 64) pages_.erase(pages_.begin());
            it = pages_.insert(std::make_pair(page, std::move(data))).first;
        }
        *value = it->second[std::size_t(offset - page)];
        return true;
    }

    bool word(std::uint64_t offset, std::uint32_t* value) const {
        if (offset & 3) return false;
        std::uint8_t b[4];
        for (unsigned i = 0; i < 4; ++i) if (!byte(offset + i, b + i)) return false;
        *value = u32(b);
        return true;
    }

private:
    ByteStorePtr file_;
    mutable std::mutex mutex_;
    mutable std::map<std::uint64_t, std::vector<std::uint8_t>> pages_;
};

class BochsStore final : public IByteStore {
public:
    BochsStore(ByteStorePtr file, ByteStorePtr parent)
        : file_(std::move(file)), parent_(std::move(parent)), table_(file_) {}

    bool init(std::string* error) {
        const auto fail = [error](const char* message) {
            if (error) *error = message;
            return false;
        };
        std::uint8_t h[512] = {};
        if (!file_ || !file_->readExactlyChecked(0, h, 256))
            return fail("Truncated Bochs header");
        sparse_ = u32(h) == 0x02468ace;
        if (sparse_) {
            const auto version = u32(h + 4);
            unit_ = u32(h + 8);
            count_ = u32(h + 12);
            if ((version != 1 && version != 2) || !powerOfTwo(unit_) || unit_ < 512 ||
                !count_ || count_ > 0x10000000U)
                return fail("Invalid Bochs sparse geometry");
            const std::uint64_t tableEnd = 256 + std::uint64_t(count_) * 4;
            data_ = ((tableEnd + unit_ - 1) / unit_) * unit_;
            const std::uint64_t capacity = std::uint64_t(count_) * unit_;
            size_ = version == 2 ? u64(h + 16) : capacity;
            if (!size_ || (size_ & 511) || size_ > capacity ||
                size_ > std::uint64_t(std::numeric_limits<std::int64_t>::max()) ||
                !contains(file_, 0, data_) || file_->capacity() % unit_)
                return fail("Invalid Bochs sparse size or table");
        } else {
            if (!file_->readExactlyChecked(0, h, 512) ||
                !field(h, 32, "Bochs Virtual HD Image") || !field(h + 32, 16, "Redolog"))
                return fail("Invalid Bochs redolog header");
            const auto version = u32(h + 64);
            growing_ = field(h + 48, 16, "Growing");
            if (!growing_ && !field(h + 48, 16, "Undoable") && !field(h + 48, 16, "Volatile"))
                return fail("Unsupported Bochs redolog subtype");
            if ((version != 0x10000 && version != 0x20000) || u32(h + 68) != 512)
                return fail("Unsupported Bochs redolog version");
            count_ = u32(h + 72);
            bitmap_ = u32(h + 76);
            unit_ = u32(h + 80);
            size_ = u64(h + (version == 0x10000 ? 84 : 88));
            if (!count_ || count_ > 0x100000 || !bitmap_ || !powerOfTwo(unit_) ||
                unit_ < 512 || unit_ > 0x800000 || std::uint64_t(bitmap_) * 8 < unit_ / 512 ||
                !size_ || (size_ & 511) || (size_ - 1) / unit_ >= count_ ||
                size_ > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
                return fail("Invalid Bochs redolog geometry");
            data_ = 512 + std::uint64_t(count_) * 4;
            bitmapSpan_ = (std::uint64_t(bitmap_) + 511) & ~std::uint64_t(511);
            stride_ = bitmapSpan_ + unit_;
            if (!contains(file_, 0, data_)) return fail("Truncated Bochs catalog");
            if (!growing_ && !parent_) return fail("Bochs redolog requires a base image");
            if (growing_ && parent_) return fail("Growing image cannot have a base");
        }
        if (parent_ && std::uint64_t(parent_->capacity()) != size_)
            return fail("Bochs parent size mismatch");
        if (sparse_ && parent_) {
            const auto* sparseParent = dynamic_cast<const BochsStore*>(parent_.get());
            if (!sparseParent || !sparseParent->sparse_ || sparseParent->unit_ != unit_ ||
                sparseParent->count_ != count_)
                return fail("Bochs sparse parent geometry mismatch");
        }
        return true;
    }

    std::int64_t capacity() const override { return std::int64_t(size_); }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (pos < 0 || !dst || count <= 0 || std::uint64_t(pos) >= size_) return 0;
        const int want = int(std::min<std::uint64_t>(count, size_ - std::uint64_t(pos)));
        int done = 0;
        std::uint64_t bitmapStart = std::numeric_limits<std::uint64_t>::max();
        std::vector<std::uint8_t> bits;
        while (done < want) {
            const std::uint64_t logical = std::uint64_t(pos) + done;
            const std::uint64_t index = logical / unit_, within = logical % unit_;
            std::uint32_t page = 0;
            if (index >= count_ || !table_.word((sparse_ ? 256 : 512) + index * 4, &page))
                return -1;
            std::uint64_t amount = std::min<std::uint64_t>(want - done, unit_ - within);
            bool present = page != 0xffffffffU;
            std::uint64_t physical = 0;
            if (present && sparse_) {
                const std::uint64_t start = data_ + std::uint64_t(page) * unit_;
                if (!contains(file_, start, unit_)) return -1;
                physical = start + within;
            } else if (present) {
                if (page >= count_) return -1;
                const std::uint64_t start = data_ + std::uint64_t(page) * stride_;
                if (!contains(file_, start, stride_)) return -1;
                const std::uint64_t sector = within / 512;
                if (bitmapStart != start) {
                    bits.resize(std::size_t((unit_ / 512 + 7) / 8));
                    if (!file_->readExactlyChecked(std::int64_t(start), bits.data(), int(bits.size())))
                        return -1;
                    bitmapStart = start;
                }
                const auto hasSector = [&](std::uint64_t s) {
                    return (bits[std::size_t(s / 8)] & (1U << (s % 8))) != 0;
                };
                present = hasSector(sector);
                const std::uint64_t end = within + amount;
                std::uint64_t next = (sector + 1) * 512;
                while (next < end && hasSector(next / 512) == present) next += 512;
                amount = std::min(end, next) - within;
                physical = start + bitmapSpan_ + within;
            }
            if (present) {
                if (!file_->readExactlyChecked(std::int64_t(physical), dst + done, int(amount)))
                    return -1;
            } else if (parent_) {
                if (!parent_->readExactlyChecked(std::int64_t(logical), dst + done, int(amount)))
                    return -1;
            } else {
                std::fill(dst + done, dst + done + amount, std::uint8_t(0));
            }
            done += int(amount);
        }
        return done;
    }

private:
    ByteStorePtr file_, parent_;
    TableReader table_;
    std::uint64_t size_ = 0, unit_ = 0, count_ = 0, data_ = 0;
    std::uint64_t bitmap_ = 0, bitmapSpan_ = 0, stride_ = 0;
    bool sparse_ = false, growing_ = false;
};

}  // namespace

bool isBochsSparse(const ByteStorePtr& file) {
    std::uint8_t h[8];
    return file && file->readExactlyChecked(0, h, 8) && u32(h) == 0x02468ace;
}

bool isBochsJournal(const ByteStorePtr& file) {
    std::uint8_t h[40];
    return file && file->readExactlyChecked(0, h, 40) &&
           field(h, 32, "Bochs Virtual HD Image") && field(h + 32, 8, "Redolog");
}

bool isBochsOverlay(const ByteStorePtr& file) {
    std::uint8_t h[64];
    return file && file->readExactlyChecked(0, h, 64) &&
           field(h, 32, "Bochs Virtual HD Image") && field(h + 32, 16, "Redolog") &&
           (field(h + 48, 16, "Undoable") || field(h + 48, 16, "Volatile"));
}

ByteStorePtr openBochsDisk(const ByteStorePtr& file, const ByteStorePtr& parent,
                           std::string* error) {
    if (error) error->clear();
    auto disk = std::make_shared<BochsStore>(file, parent);
    return disk->init(error) ? disk : nullptr;
}

}  // namespace fs
}  // namespace peare

#include "QedDisk.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

namespace peare {
namespace fs {
namespace {

const std::uint64_t kBacking = 1;
const std::uint64_t kDirty = 2;
const std::uint64_t kRawBacking = 4;
const std::uint64_t kPage = 4096;

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t le64(const std::uint8_t* p) {
    return std::uint64_t(le32(p)) | (std::uint64_t(le32(p + 4)) << 32);
}

bool powerOfTwo(std::uint64_t n) { return n && !(n & (n - 1)); }

bool inside(std::uint64_t offset, std::uint64_t size, std::int64_t capacity) {
    return capacity >= 0 && offset <= std::uint64_t(capacity) &&
           size <= std::uint64_t(capacity) - offset;
}

struct Header {
    std::uint64_t cluster = 0, tableBytes = 0, headerBytes = 0;
    std::uint64_t features = 0, l1 = 0, size = 0;
    std::uint32_t backingOffset = 0, backingSize = 0;
};

bool readHeader(const ByteStorePtr& file, Header* h, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    std::uint8_t b[64];
    if (!file || !file->readExactlyChecked(0, b, sizeof(b)) ||
        le32(b) != 0x00444551U) return fail("Invalid or truncated QED header");
    h->cluster = le32(b + 4);
    const std::uint64_t tables = le32(b + 8);
    const std::uint64_t headers = le32(b + 12);
    h->features = le64(b + 16);
    h->l1 = le64(b + 40);
    h->size = le64(b + 48);
    h->backingOffset = le32(b + 56);
    h->backingSize = le32(b + 60);
    if (!powerOfTwo(h->cluster) || h->cluster < 4096 || h->cluster > (1ULL << 26) ||
        !powerOfTwo(tables) || tables > 16 || !headers)
        return fail("Invalid QED cluster or table geometry");
    h->tableBytes = h->cluster * tables;
    h->headerBytes = h->cluster * headers;
    if (h->features & ~(kBacking | kDirty | kRawBacking))
        return fail("Unsupported QED feature bits");
    if ((h->features & kRawBacking) && !(h->features & kBacking))
        return fail("QED raw backing flag without a backing file");
    if (!h->size || (h->size & 511) ||
        h->size > std::uint64_t(std::numeric_limits<std::int64_t>::max()) ||
        (h->size - 1) / h->cluster / (h->tableBytes / 8) >= h->tableBytes / 8)
        return fail("Invalid QED virtual disk size");
    if (!inside(0, h->headerBytes, file->capacity()) || h->l1 < h->headerBytes ||
        h->l1 % h->cluster || !inside(h->l1, h->tableBytes, file->capacity()))
        return fail("Invalid QED L1 table location");
    if ((h->features & kBacking) &&
        (!h->backingSize || h->backingSize > 1024 * 1024 || h->backingOffset < 64 ||
         h->backingOffset > h->headerBytes || h->backingSize > h->headerBytes - h->backingOffset))
        return fail("Invalid QED backing filename");
    return true;
}

class QedStore final : public IByteStore {
public:
    QedStore(ByteStorePtr file, Header header, ByteStorePtr backing)
        : file_(std::move(file)), h_(header), backing_(std::move(backing)) {}

    std::int64_t capacity() const override { return std::int64_t(h_.size); }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (pos < 0 || !dst || count <= 0 || std::uint64_t(pos) >= h_.size) return 0;
        const int want = int(std::min<std::uint64_t>(count, h_.size - std::uint64_t(pos)));
        int done = 0;
        while (done < want) {
            const std::uint64_t logical = std::uint64_t(pos) + done;
            const std::uint64_t inCluster = logical % h_.cluster;
            const int n = int(std::min<std::uint64_t>(want - done, h_.cluster - inCluster));
            const std::uint64_t index = logical / h_.cluster;
            const std::uint64_t entries = h_.tableBytes / 8;
            std::uint64_t l2 = 0, data = 0;
            if (!entry(h_.l1 + (index / entries) * 8, &l2)) return -1;
            if (l2 && (!validRange(l2, h_.tableBytes) ||
                       !entry(l2 + (index % entries) * 8, &data))) return -1;
            if (data > 1) {
                if (!validRange(data, h_.cluster) ||
                    (data < l2 + h_.tableBytes && l2 < data + h_.cluster) ||
                    !file_->readExactlyChecked(std::int64_t(data + inCluster), dst + done, n))
                    return -1;
            } else if (data == 0 && backing_ && logical < std::uint64_t(backing_->capacity())) {
                const int fromBase = int(std::min<std::uint64_t>(n,
                    std::uint64_t(backing_->capacity()) - logical));
                if (!backing_->readExactlyChecked(std::int64_t(logical), dst + done, fromBase)) return -1;
                std::fill(dst + done + fromBase, dst + done + n, std::uint8_t(0));
            } else {
                std::fill(dst + done, dst + done + n, std::uint8_t(0));
            }
            done += n;
        }
        return done;
    }

    bool check(std::string* error) const {
        // A dirty image must have consistent allocation metadata before it is read.
        std::map<std::uint64_t, std::uint64_t> ranges;
        ranges[0] = h_.headerBytes;
        const auto add = [&ranges](std::uint64_t off, std::uint64_t length) {
            auto next = ranges.lower_bound(off);
            if ((next != ranges.end() && length > next->first - off) ||
                (next != ranges.begin() && std::prev(next)->second > off - std::prev(next)->first))
                return false;
            ranges[off] = length;
            return true;
        };
        if (!add(h_.l1, h_.tableBytes)) return false;
        const std::uint64_t entries = h_.tableBytes / 8;
        const std::uint64_t clusters = (h_.size - 1) / h_.cluster + 1;
        for (std::uint64_t i = 0; i < entries; ++i) {
            std::uint64_t l2 = 0;
            if (!entry(h_.l1 + i * 8, &l2)) return false;
            if (!l2) continue;
            if (i >= (clusters - 1) / entries + 1 || !validRange(l2, h_.tableBytes) ||
                !add(l2, h_.tableBytes)) return false;
            for (std::uint64_t j = 0; j < entries; ++j) {
                std::uint64_t data = 0;
                if (!entry(l2 + j * 8, &data)) return false;
                if (data <= 1) continue;
                if (j >= clusters - i * entries || !validRange(data, h_.cluster) ||
                    !add(data, h_.cluster)) return false;
            }
        }
        (void)error;
        return true;
    }

private:
    bool validRange(std::uint64_t offset, std::uint64_t length) const {
        return offset >= h_.headerBytes && offset % h_.cluster == 0 &&
               (offset >= h_.l1 + h_.tableBytes || offset + length <= h_.l1) &&
               inside(offset, length, file_->capacity());
    }

    bool entry(std::uint64_t offset, std::uint64_t* value) const {
        const std::uint64_t page = offset & ~(kPage - 1);
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = pages_.find(page);
        if (it == pages_.end()) {
            if (!inside(page, kPage, file_->capacity())) return false;
            std::vector<std::uint8_t> bytes(kPage);
            if (!file_->readExactlyChecked(std::int64_t(page), bytes.data(), int(kPage))) return false;
            if (pages_.size() >= 64) pages_.erase(pages_.begin());
            it = pages_.insert(std::make_pair(page, std::move(bytes))).first;
        }
        *value = le64(it->second.data() + (offset - page));
        return true;
    }

    ByteStorePtr file_, backing_;
    Header h_;
    mutable std::mutex mutex_;
    mutable std::map<std::uint64_t, std::vector<std::uint8_t>> pages_;
};

}  // namespace

ByteStorePtr openQedDisk(const ByteStorePtr& file, const QedBackingResolver& resolve,
                        std::string* error) {
    if (error) error->clear();
    Header h;
    if (!readHeader(file, &h, error)) return nullptr;
    ByteStorePtr backing;
    if (h.features & kBacking) {
        std::vector<std::uint8_t> name(h.backingSize);
        if (!file->readExactlyChecked(h.backingOffset, name.data(), int(name.size())) ||
            std::find(name.begin(), name.end(), std::uint8_t(0)) != name.end()) {
            if (error) *error = "Invalid QED backing filename bytes";
            return nullptr;
        }
        if (resolve) backing = resolve(std::string(name.begin(), name.end()), (h.features & kRawBacking) != 0, error);
        if (!backing || backing->capacity() < 0) {
            if (error && error->empty()) *error = "QED backing file is unavailable";
            return nullptr;
        }
    }
    std::shared_ptr<QedStore> disk = std::make_shared<QedStore>(file, h, backing);
    if ((h.features & kDirty) && !disk->check(error)) {
        if (error) *error = "Inconsistent dirty QED image";
        return nullptr;
    }
    return disk;
}

}  // namespace fs
}  // namespace peare

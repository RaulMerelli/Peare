#include "SparseImageDisk.h"

#include <array>
#include <limits>
#include <map>

namespace peare {
namespace fs {
namespace {

const std::int64_t kHeader = 4096;
const std::uint64_t kMaxBand = 1ULL << 32;

std::uint32_t be32(const std::uint8_t* p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
}

std::uint64_t be64(const std::uint8_t* p) {
    return (std::uint64_t(be32(p)) << 32) | be32(p + 4);
}

class SparseImageStore final : public IByteStore {
public:
    SparseImageStore(ByteStorePtr source, std::int64_t size, std::int64_t band,
                     std::map<std::uint32_t, std::int64_t> slots)
        : source_(std::move(source)), size_(size), band_(band), slots_(std::move(slots)) {}

    std::int64_t capacity() const override { return size_; }
    bool validate() const override { return source_->validate(); }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || pos >= size_) return 0;
        const int wanted = int(std::min<std::int64_t>(count, size_ - pos));
        int done = 0;
        while (done < wanted) {
            const std::int64_t at = pos + done, within = at % band_;
            const int n = int(std::min<std::int64_t>(wanted - done, band_ - within));
            const auto slot = slots_.find(std::uint32_t(at / band_));
            if (slot == slots_.end()) std::fill(dst + done, dst + done + n, std::uint8_t(0));
            else if (!source_->readExactlyChecked(slot->second + within, dst + done, n)) return -1;
            done += n;
        }
        return done;
    }

private:
    ByteStorePtr source_;
    std::int64_t size_, band_;
    std::map<std::uint32_t, std::int64_t> slots_;
};

}  // namespace

ByteStorePtr openSparseImage(const ByteStorePtr& source, std::string* error) {
    const auto fail = [error](const char* message) -> ByteStorePtr {
        if (error) *error = message;
        return nullptr;
    };
    if (error) error->clear();
    std::array<std::uint8_t, 4096> header;
    if (!source || !source->readExactlyChecked(0, header.data(), int(header.size())) ||
        std::memcmp(header.data(), "sprs", 4) != 0) return fail("Invalid sparseimage header");
    if (be32(header.data() + 4) != 3) return fail("Unsupported sparseimage version");
    const std::uint64_t band = std::uint64_t(be32(header.data() + 8)) * 512;
    std::uint64_t sectors = be64(header.data() + 28);
    if (!sectors) sectors = be32(header.data() + 16);
    const std::uint64_t limit = std::uint64_t(std::numeric_limits<std::int64_t>::max());
    if (!band || band > kMaxBand || !sectors || sectors > limit / 512)
        return fail("Invalid sparseimage geometry");
    const std::uint64_t size = sectors * 512, bands = 1 + (size - 1) / band;
    if (bands > std::numeric_limits<std::uint32_t>::max()) return fail("Too many sparseimage bands");
    std::map<std::uint32_t, std::int64_t> slots;
    const std::uint64_t fileSize = std::uint64_t(source->capacity());
    std::uint64_t offset = 0;
    bool first = true;
    for (;;) {
        const std::size_t table = first ? 64 : 56;
        const std::uint64_t next = be64(header.data() + (first ? 20 : 12));
        const std::size_t entries = (header.size() - table) / 4;
        std::size_t used = 0;
        for (; used < entries; ++used) {
            const std::uint32_t index = be32(header.data() + table + used * 4);
            if (!index) break;
            if (index > bands || slots.count(index - 1)) return fail("Invalid sparseimage band map");
            const std::uint64_t start = offset + kHeader + std::uint64_t(used) * band;
            const std::uint64_t length = std::min(band, size - std::uint64_t(index - 1) * band);
            if (start > fileSize || length > fileSize - start)
                return fail("Truncated sparseimage band");
            slots[index - 1] = std::int64_t(start);
        }
        if (!next) break;
        const std::uint64_t end = offset + kHeader + std::uint64_t(entries) * band;
        if (used != entries || next < end || next % 512 || next > fileSize || fileSize - next < kHeader)
            return fail("Invalid sparseimage extension offset");
        offset = next;
        if (!source->readExactlyChecked(std::int64_t(offset), header.data(), int(header.size())) ||
            std::memcmp(header.data(), "sprs", 4) != 0) return fail("Invalid sparseimage extension header");
        first = false;
    }
    return std::make_shared<SparseImageStore>(source, std::int64_t(size), std::int64_t(band), std::move(slots));
}

}  // namespace fs
}  // namespace peare

#include "CowDisk.h"

#include <algorithm>
#include <limits>
#include <utility>

namespace peare {
namespace fs {
namespace {

std::uint32_t be32(const std::uint8_t* p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | p[3];
}

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t number64(const std::uint8_t* p, bool little) {
    return little ? std::uint64_t(le32(p)) | (std::uint64_t(le32(p + 4)) << 32)
                  : (std::uint64_t(be32(p)) << 32) | be32(p + 4);
}

bool powerOfTwo(std::uint32_t n) { return n && !(n & (n - 1)); }

std::uint64_t alignUp(std::uint64_t n, std::uint32_t alignment) {
    return (n + alignment - 1) & ~std::uint64_t(alignment - 1);
}

struct Header {
    std::uint64_t size = 0, bitmap = 0, data = 0;
    std::uint32_t sector = 0;
    std::string backing;
};

bool candidate(const std::vector<std::uint8_t>& b, std::size_t nameOffset,
               std::size_t nameLength, std::uint64_t bitmap, std::uint64_t size,
               std::uint32_t sector, std::uint32_t alignment,
               std::int64_t fileSize, Header* result) {
    if (nameOffset + nameLength > b.size() || !powerOfTwo(sector) || sector < 512 ||
        sector > 65536 || !powerOfTwo(alignment) || alignment < sector ||
        alignment > 1024 * 1024 || !size || size % sector ||
        size > std::uint64_t(std::numeric_limits<std::int64_t>::max()) - 2 * alignment)
        return false;
    const auto begin = b.begin() + nameOffset;
    const auto end = std::find(begin, begin + nameLength, std::uint8_t(0));
    if (end == begin + nameLength) return false;
    const std::uint64_t sectors = size / sector;
    const std::uint64_t bytes = (sectors + 7) / 8;
    const std::uint64_t data = alignUp(bitmap + bytes, alignment);
    if (fileSize < 0 || bitmap + bytes > std::uint64_t(fileSize) ||
        data > std::uint64_t(std::numeric_limits<std::int64_t>::max()) - size)
        return false;
    result->size = size;
    result->sector = sector;
    result->bitmap = bitmap;
    result->data = data;
    result->backing.assign(begin, end);
    return true;
}

bool readHeader(const ByteStorePtr& file, Header* h) {
    if (!file || file->capacity() < 280) return false;
    const auto b = file->readRange(0, std::min<std::int64_t>(file->capacity(), 4140));
    if (b.size() < 280) return false;
    const bool little = le32(b.data()) == 0x4f4f4f4dU;
    if (!little && be32(b.data()) != 0x4f4f4f4dU) return false;
    const std::uint32_t version = little ? le32(b.data() + 4) : be32(b.data() + 4);
    if (version == 1) {
        // V1 stored native fields even when the magic was written in network order.
        for (const bool nativeLittle : {true, false}) {
            const auto u32 = nativeLittle ? le32 : be32;
            for (const std::size_t off : {std::size_t(268), std::size_t(272)}) {
                if (off + 12 > b.size()) continue;
                const auto sector = u32(b.data() + off + 8);
                const std::uint64_t header = off == 268 ? 280 : 288;
                if (candidate(b, 8, 256, header, number64(b.data() + off, nativeLittle),
                              sector, sector, file->capacity(), h)) return true;
            }
        }
    } else if (!little && version == 2) {
        // QEMU used a 1024-byte name and native structure padding; UML used 4096.
        for (const std::size_t name : {std::size_t(1024), std::size_t(4096)}) {
            for (const std::size_t pad : {std::size_t(0), std::size_t(4)}) {
                const std::size_t off = 8 + name + 4 + pad;
                const std::size_t header = off + 12 + (pad ? 4 : 0);
                if (header > b.size()) continue;
                const auto sector = be32(b.data() + off + 8);
                if (candidate(b, 8, name, header, number64(b.data() + off, false),
                              sector, sector, file->capacity(), h)) return true;
            }
        }
    } else if (!little && version == 3 && b.size() >= 4136) {
        // Older 64-bit UML tools wrote an unpacked header with a 64-bit mtime.
        for (const bool broken : {false, true}) {
            const std::size_t off = broken ? 16 : 12;
            const std::size_t name = broken ? 36 : 32;
            const std::uint32_t sector = be32(b.data() + off + 8);
            const std::uint32_t align = be32(b.data() + off + 12);
            if (be32(b.data() + off + 16) != 0 || b[name] == 0 ||
                !powerOfTwo(align) || align > 1024 * 1024) continue;
            const std::uint64_t bitmap = alignUp(broken ? 4136 : 4128, align);
            if (candidate(b, name, 4096, bitmap, number64(b.data() + off, false),
                          sector, align, file->capacity(), h)) return true;
        }
    }
    return false;
}

class CowStore final : public IByteStore {
public:
    CowStore(ByteStorePtr file, Header h, ByteStorePtr backing)
        : file_(std::move(file)), h_(std::move(h)), backing_(std::move(backing)) {}

    std::int64_t capacity() const override { return std::int64_t(h_.size); }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (pos < 0 || !dst || count <= 0 || std::uint64_t(pos) >= h_.size) return 0;
        const int want = int(std::min<std::uint64_t>(count, h_.size - std::uint64_t(pos)));
        int done = 0;
        while (done < want) {
            const std::uint64_t logical = std::uint64_t(pos) + done;
            const int chunk = std::min(want - done, 1024 * 1024);
            const std::uint64_t first = logical / h_.sector;
            const std::uint64_t last = (logical + chunk - 1) / h_.sector;
            const std::size_t bytes = std::size_t((last - first + first % 8) / 8 + 1);
            std::vector<std::uint8_t> bitmap(bytes);
            if (!file_->readExactlyChecked(std::int64_t(h_.bitmap + first / 8),
                                            bitmap.data(), int(bytes))) return -1;
            const auto allocated = [&](std::uint64_t offset) {
                const std::uint64_t bit = offset / h_.sector - first + first % 8;
                return (bitmap[std::size_t(bit / 8)] & (1U << (bit % 8))) != 0;
            };
            int used = 0;
            while (used < chunk) {
                const std::uint64_t offset = logical + used;
                const bool changed = allocated(offset);
                int n = int(std::min<std::uint64_t>(chunk - used, h_.sector - offset % h_.sector));
                while (n < chunk - used && allocated(offset + n) == changed)
                    n += int(std::min<std::uint64_t>(chunk - used - n, h_.sector));
                if (changed) {
                    if (!file_->readExactlyChecked(std::int64_t(h_.data + offset), dst + done + used, n))
                        return -1;
                } else if (backing_ && offset < std::uint64_t(backing_->capacity())) {
                    const int fromBase = int(std::min<std::uint64_t>(n,
                        std::uint64_t(backing_->capacity()) - offset));
                    if (!backing_->readExactlyChecked(std::int64_t(offset), dst + done + used, fromBase))
                        return -1;
                    std::fill(dst + done + used + fromBase, dst + done + used + n, std::uint8_t(0));
                } else {
                    std::fill(dst + done + used, dst + done + used + n, std::uint8_t(0));
                }
                used += n;
            }
            done += chunk;
        }
        return done;
    }

private:
    ByteStorePtr file_, backing_;
    Header h_;
};

}  // namespace

ByteStorePtr openCowDisk(const ByteStorePtr& file, const CowBackingResolver& resolve,
                         std::string* error) {
    if (error) error->clear();
    Header h;
    if (!readHeader(file, &h)) {
        if (error) *error = "Invalid or unsupported COW header";
        return nullptr;
    }
    ByteStorePtr backing;
    if (!h.backing.empty()) {
        if (resolve) backing = resolve(h.backing, error);
        if (!backing || backing->capacity() < 0) {
            if (error && error->empty()) *error = "COW backing file is unavailable";
            return nullptr;
        }
    }
    return std::make_shared<CowStore>(file, std::move(h), backing);
}

}  // namespace fs
}  // namespace peare

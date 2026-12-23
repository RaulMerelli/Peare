#include "CloopDisk.h"
#include "../compression/Lz4Block.h"
#include "../compression/Lzo1x.h"
#include "../modules/XzModule.h"
#include "../../common/compression/DeflateDecoder.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <mutex>
#include <vector>

namespace peare {
namespace fs {
namespace {

const std::int64_t kHeaderSize = 136;
const std::uint32_t kMaxBlockSize = 64 * 1024 * 1024;
const std::uint64_t kOffsetMask = UINT64_C(0x0fffffffffffffff);

std::uint32_t be32(const std::uint8_t* p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
}

std::uint64_t be64(const std::uint8_t* p) {
    return (std::uint64_t(be32(p)) << 32) | be32(p + 4);
}

int version(const std::uint8_t* p, std::size_t n) {
    if (!p || n < kHeaderSize) return 0;
    const std::uint32_t block = be32(p + 128), count = be32(p + 132);
    if (!block || block % 512 || block > kMaxBlockSize || !count) return 0;
    if (std::memcmp(p, "#!/bin/sh\n", 10) != 0) return 0;
    if (std::memcmp(p + 11, "V4.0", 4) == 0) return 4;
    if (std::memcmp(p + 11, "V2.0", 4) == 0) return 2;
    const char* text = reinterpret_cast<const char*>(p);
    const char cloop[] = "cloop", mount[] = "mount";
    const char* end = std::find(text, text + 128, '\0');
    if (std::search(text, end, cloop, cloop + sizeof(cloop) - 1) == end ||
        std::search(text, end, mount, mount + sizeof(mount) - 1) == end) return 0;
    return 1;
}

struct Layout {
    int version = 0;
    int width = 0;
    std::uint32_t block = 0, count = 0;
    std::int64_t index = 0, lower = 0, upper = 0;
};

bool readOffset(const ByteStorePtr& file, const Layout& layout, std::uint64_t i,
                std::uint64_t* offset, unsigned* method) {
    std::uint8_t b[8];
    if (i > layout.count || !file->readExactlyChecked(
            layout.index + std::int64_t(i * layout.width), b, layout.width)) return false;
    const std::uint64_t value = layout.width == 4 ? be32(b) : be64(b);
    *method = layout.version == 4 ? unsigned(value >> 60) : 0;
    *offset = layout.version == 4 ? value & kOffsetMask : value;
    return true;
}

bool configure(const ByteStorePtr& file, const std::uint8_t* header, int v,
               bool footer, int width, Layout* out) {
    Layout l;
    l.version = v; l.width = width;
    l.block = be32(header + 128); l.count = be32(header + 132);
    const std::int64_t size = file->capacity();
    const std::uint64_t table = (std::uint64_t(l.count) + 1) * width;
    if (size < kHeaderSize || table > std::uint64_t(size - kHeaderSize) ||
        std::uint64_t(l.count) * l.block > std::uint64_t(INT64_MAX)) return false;
    l.index = footer ? size - kHeaderSize - std::int64_t(table) : kHeaderSize;
    l.lower = footer ? 0 : l.index + std::int64_t(table);
    l.upper = footer ? l.index : size;
    std::uint64_t previous = 0;
    unsigned method = 0;
    if (!readOffset(file, l, 0, &previous, &method) ||
        previous < std::uint64_t(l.lower) || previous > std::uint64_t(l.upper)) return false;
    // Historical headers have no version marker. Their first offset identifies
    // the 32-bit or 64-bit index without guessing from the filename.
    if (v == 1 && previous != std::uint64_t(l.lower)) return false;
    std::vector<std::uint8_t> page(64 * 1024);
    std::uint64_t i = 0;
    while (i <= l.count) {
        const std::uint64_t remaining = std::uint64_t(l.count) + 1 - i;
        const std::size_t entries = std::size_t(std::min<std::uint64_t>(remaining, page.size() / width));
        if (!file->readExactlyChecked(l.index + std::int64_t(i * width), page.data(),
                                     int(entries * width))) return false;
        for (std::size_t j = 0; j < entries; ++j, ++i) {
            const std::uint64_t raw = width == 4 ? be32(page.data() + j * width)
                                                 : be64(page.data() + j * width);
            const unsigned flags = v == 4 ? unsigned(raw >> 60) : 0;
            const std::uint64_t offset = v == 4 ? raw & kOffsetMask : raw;
            if (offset < std::uint64_t(l.lower) || offset > std::uint64_t(l.upper) ||
                (i < l.count && flags > 4) || (i && offset <= previous)) return false;
            previous = offset;
        }
    }
    *out = l;
    return true;
}

class CloopStore final : public IByteStore {
public:
    CloopStore(ByteStorePtr file, Layout layout) : file_(std::move(file)), layout_(layout) {}
    std::int64_t capacity() const override { return std::int64_t(layout_.count) * layout_.block; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || pos >= capacity()) return 0;
        const int wanted = int(std::min<std::int64_t>(count, capacity() - pos));
        int done = 0;
        std::lock_guard<std::mutex> lock(mutex_);
        while (done < wanted) {
            const std::uint64_t at = std::uint64_t(pos + done);
            const std::uint32_t block = std::uint32_t(at / layout_.block);
            const std::size_t within = std::size_t(at % layout_.block);
            if (cached_ != block && !load(block)) break;
            const int n = int(std::min<std::size_t>(wanted - done, cache_.size() - within));
            std::memcpy(dst + done, cache_.data() + within, std::size_t(n));
            done += n;
        }
        return done;
    }

private:
    bool load(std::uint32_t block) const {
        std::uint64_t start = 0, end = 0;
        unsigned method = 0, ignored = 0;
        if (!readOffset(file_, layout_, block, &start, &method) ||
            !readOffset(file_, layout_, std::uint64_t(block) + 1, &end, &ignored) ||
            end <= start || end - start > std::uint64_t(layout_.block) * 2 + 1024 * 1024)
            return false;
        std::vector<std::uint8_t> input(std::size_t(end - start)), decoded;
        if (!file_->readExactlyChecked(std::int64_t(start), input.data(), int(input.size()))) return false;
        bool ok = false;
        switch (method) {
        case 0: ok = compression::inflateZlibExact(input, layout_.block, &decoded); break;
        case 1: if (input.size() == layout_.block) { decoded.swap(input); ok = true; } break;
        case 2: ok = XzModule::decodePayload(input, &decoded, layout_.block); break;
        case 3: ok = decompressLz4Block(input.data(), input.size(), &decoded, layout_.block); break;
        case 4: decoded = compression::decompressLzo1xBlock(input, layout_.block, false, true);
                ok = true; break;
        default: break;
        }
        if (!ok || decoded.size() != layout_.block) return false;
        cache_.swap(decoded);
        cached_ = block;
        return true;
    }

    ByteStorePtr file_;
    Layout layout_;
    mutable std::mutex mutex_;
    mutable std::uint32_t cached_ = std::numeric_limits<std::uint32_t>::max();
    mutable std::vector<std::uint8_t> cache_;
};

}  // namespace

bool hasCloopPrefix(const std::uint8_t* data, std::size_t size) {
    return version(data, size) != 0;
}

bool isCloopDisk(const ByteStorePtr& file) {
    if (!file || file->capacity() < kHeaderSize) return false;
    std::uint8_t header[kHeaderSize];
    if (file->readExactlyChecked(0, header, sizeof(header)) && version(header, sizeof(header))) return true;
    return file->cheapRandomAccess() &&
        file->readExactlyChecked(file->capacity() - kHeaderSize, header, sizeof(header)) &&
        version(header, sizeof(header)) >= 2;
}

ByteStorePtr openCloopDisk(const ByteStorePtr& file, std::string* error) {
    const auto fail = [error]() -> ByteStorePtr {
        if (error) *error = "Invalid cloop header or block index";
        return nullptr;
    };
    if (!file || file->capacity() < kHeaderSize) return fail();
    std::uint8_t header[kHeaderSize];
    if (!file->readExactlyChecked(0, header, sizeof(header))) return fail();
    int v = version(header, sizeof(header));
    bool footer = false;
    if (!v) {
        footer = true;
        if (!file->cheapRandomAccess() || !file->readExactlyChecked(file->capacity() - kHeaderSize,
                header, sizeof(header)) || (v = version(header, sizeof(header))) < 2) return fail();
    }
    Layout layout;
    if (v == 1) {
        if (!configure(file, header, v, false, 4, &layout) &&
            !configure(file, header, v, false, 8, &layout)) return fail();
    } else if (!configure(file, header, v, footer, 8, &layout)) return fail();
    return std::make_shared<CloopStore>(file, layout);
}

}  // namespace fs
}  // namespace peare

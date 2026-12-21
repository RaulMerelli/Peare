#include "AmigaRdb.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

namespace peare {
namespace fs {
namespace {

std::uint32_t word(const std::uint8_t* p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | p[3];
}

bool readBlock(const ByteStorePtr& disk, std::uint64_t offset, std::size_t size,
               const char* id, std::vector<std::uint8_t>* data) {
    if (!disk || !data || disk->capacity() < 0 || offset > std::uint64_t(disk->capacity()) ||
        size > std::uint64_t(disk->capacity()) - offset || size > 4096) return false;
    data->resize(size);
    if (!disk->readExactlyChecked(std::int64_t(offset), data->data(), int(size)) ||
        std::memcmp(data->data(), id, 4)) return false;
    const std::uint32_t count = word(data->data() + 4);
    if (count < 3 || count > size / 4) return false;
    std::uint32_t sum = 0;
    for (std::uint32_t i = 0; i < count; ++i) sum += word(data->data() + 4 * i);
    return sum == 0;
}

bool findRoot(const ByteStorePtr& disk, std::uint32_t* blockBytes,
              std::vector<std::uint8_t>* root) {
    if (!disk || disk->capacity() < 512) return false;
    const std::size_t length = std::size_t(disk->capacity() < 65536 ? disk->capacity() : 65536);
    std::vector<std::uint8_t> prefix(length);
    if (!disk->readExactlyChecked(0, prefix.data(), int(length))) return false;
    for (std::size_t offset = 0; offset + 20 <= length; offset += 512) {
        const std::uint8_t* header = prefix.data() + offset;
        if (std::memcmp(header, "RDSK", 4)) continue;
        const std::uint32_t bytes = word(header + 16);
        if (bytes < 512 || bytes > 4096 || (bytes & (bytes - 1)) ||
            offset % bytes || offset / bytes >= 16) continue;
        if (readBlock(disk, offset, bytes, "RDSK", root) && word(root->data() + 4) >= 10) {
            *blockBytes = bytes;
            return true;
        }
    }
    return false;
}

std::string driveName(const std::uint8_t* p) {
    const unsigned size = p[0];
    if (size > 31) return {};
    std::string name;
    for (unsigned i = 0; i < size; ++i) {
        const unsigned c = p[i + 1];
        if (c < 32 || c == '/' || c == '\\') return {};
        if (c < 128) name += char(c);
        else {
            name += char(0xc0 | (c >> 6));
            name += char(0x80 | (c & 63));
        }
    }
    return name;
}

typedef std::map<std::uint32_t, std::uint32_t> BlockMap;

bool readBadBlocks(const ByteStorePtr& disk, const std::vector<std::uint8_t>& root,
                   std::uint32_t bytes, BlockMap* mappings) {
    std::uint32_t next = word(root.data() + 24);
    std::set<std::uint32_t> seen;
    const std::uint64_t blocks = std::uint64_t(disk->capacity()) / bytes;
    while (next != 0xffffffffu) {
        if (seen.size() >= 4096 || !seen.insert(next).second) return false;
        std::vector<std::uint8_t> block;
        if (!readBlock(disk, std::uint64_t(next) * bytes, bytes, "BADB", &block)) return false;
        const std::uint32_t count = word(block.data() + 4);
        if (count < 6 || (count - 6) % 2) return false;
        for (std::uint32_t i = 6; i < count; i += 2) {
            const std::uint32_t bad = word(block.data() + 4 * i);
            const std::uint32_t good = word(block.data() + 4 * (i + 1));
            if (!bad && !good) break;
            if (bad == good || bad >= blocks || good >= blocks || !mappings->emplace(bad, good).second)
                return false;
        }
        next = word(block.data() + 16);
    }
    for (const auto& pair : *mappings)
        if (mappings->count(pair.second)) return false;
    return true;
}

class RemappedStore final : public IByteStore {
public:
    RemappedStore(ByteStorePtr disk, BlockMap mappings, std::uint32_t bytes)
        : disk_(std::move(disk)), mappings_(std::move(mappings)), bytes_(bytes) {}

    std::int64_t capacity() const override { return disk_->capacity(); }
    bool validate() const override { return disk_->validate(); }
    bool cheapRandomAccess() const override { return disk_->cheapRandomAccess(); }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || pos >= capacity()) return 0;
        int done = 0;
        while (done < count && pos < capacity()) {
            const std::uint64_t block = std::uint64_t(pos) / bytes_;
            const std::uint32_t within = std::uint32_t(std::uint64_t(pos) % bytes_);
            const int amount = int(std::min<std::int64_t>(
                std::min<std::int64_t>(count - done, bytes_ - within), capacity() - pos));
            const auto mapped = block <= 0xffffffffu ? mappings_.find(std::uint32_t(block))
                : mappings_.end();
            const std::int64_t source = mapped == mappings_.end() ? pos
                : std::int64_t(mapped->second) * bytes_ + within;
            const int got = disk_->read(source, dst + done, amount);
            if (got <= 0 || got > amount) break;
            done += got;
            pos += got;
        }
        return done;
    }

private:
    ByteStorePtr disk_;
    BlockMap mappings_;
    std::uint32_t bytes_;
};

}  // namespace

bool hasAmigaRdbPrefix(const std::uint8_t* data, std::size_t length) {
    if (!data) return false;
    for (std::size_t offset = 0; offset + 20 <= length && offset < 65536; offset += 512) {
        const std::uint8_t* header = data + offset;
        if (std::memcmp(header, "RDSK", 4)) continue;
        const std::uint32_t bytes = word(header + 16), count = word(header + 4);
        if (bytes < 512 || bytes > 4096 || (bytes & (bytes - 1)) || offset % bytes ||
            offset / bytes >= 16 || bytes > length - offset || count < 10 || count > bytes / 4)
            continue;
        std::uint32_t sum = 0;
        for (std::uint32_t i = 0; i < count; ++i) sum += word(header + 4 * i);
        if (!sum) return true;
    }
    return false;
}

bool hasAmigaRdb(const ByteStorePtr& disk) {
    std::uint32_t bytes = 0;
    std::vector<std::uint8_t> root;
    return findRoot(disk, &bytes, &root);
}

std::vector<PartitionInfo> readAmigaRdb(const ByteStorePtr& disk) {
    std::uint32_t bytes = 0;
    std::vector<std::uint8_t> root;
    if (!findRoot(disk, &bytes, &root)) return {};
    BlockMap mappings;
    if (!readBadBlocks(disk, root, bytes, &mappings)) return {};
    const ByteStorePtr view = mappings.empty() ? disk
        : std::make_shared<RemappedStore>(disk, mappings, bytes);
    std::uint32_t next = word(root.data() + 28);
    std::set<std::uint32_t> seen;
    std::vector<PartitionInfo> result;
    const std::uint64_t capacity = std::uint64_t(disk->capacity());
    while (next != 0xffffffffu) {
        if (seen.size() >= 4096 || !seen.insert(next).second) return {};
        std::vector<std::uint8_t> part;
        if (!readBlock(disk, std::uint64_t(next) * bytes, bytes, "PART", &part) ||
            word(part.data() + 4) < 49) return {};
        const std::uint8_t* env = part.data() + 128;
        if (word(env) < 16 || word(env + 4) != bytes / 4 || word(env + 8) != 0) return {};
        const std::uint32_t sectorsPerBlock = word(env + 16);
        if (!sectorsPerBlock || (sectorsPerBlock & (sectorsPerBlock - 1)) ||
            sectorsPerBlock > 32768 / bytes) return {};
        const std::uint64_t heads = word(env + 12), sectors = word(env + 20);
        const std::uint64_t low = word(env + 36), high = word(env + 40);
        if (!heads || !sectors || high < low || heads > capacity / bytes ||
            sectors > capacity / bytes / heads) return {};
        const std::uint64_t cylinder = heads * sectors * bytes;
        if (low >= capacity / cylinder || high >= capacity / cylinder) return {};
        const std::uint64_t start = low * cylinder, length = (high - low + 1) * cylinder;
        std::string name = driveName(part.data() + 36);
        if (name.empty()) return {};
        for (const auto& existing : result)
            if (start < std::uint64_t(existing.offset + existing.length) &&
                std::uint64_t(existing.offset) < start + length) return {};
        PartitionInfo info;
        info.typeName = "Amiga " + name;
        info.offset = std::int64_t(start);
        info.length = std::int64_t(length);
        if (!mappings.empty()) info.content = std::make_shared<SubStore>(view, info.offset, info.length);
        result.push_back(info);
        next = word(part.data() + 16);
    }
    return result;
}

}  // namespace fs
}  // namespace peare

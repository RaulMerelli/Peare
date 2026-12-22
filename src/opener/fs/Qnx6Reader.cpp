#include "Qnx6Reader.h"

#include <algorithm>
#include <limits>
#include <set>

namespace peare {
namespace fs {
namespace {

const std::uint32_t kMagic = 0x68191122;
const std::uint32_t kUnused = 0xffffffffU;
const std::uint32_t kSuperArea = 4096;
const std::uint16_t kKindMask = 0170000;
const std::uint16_t kDirectory = 0040000;
const std::uint16_t kRegular = 0100000;
const std::uint16_t kSymlink = 0120000;

std::uint32_t word32(const std::uint8_t* p, bool big) {
    std::uint32_t n = 0;
    for (unsigned i = 0; i < 4; ++i) n = (n << 8) | p[big ? i : 3 - i];
    return n;
}

bool byteOrder(const std::uint8_t* p, bool* big) {
    if (word32(p, false) == kMagic) { *big = false; return true; }
    if (word32(p, true) == kMagic) { *big = true; return true; }
    return false;
}

std::uint32_t checksum(const std::uint8_t* p) {
    std::uint32_t crc = 0;
    for (unsigned i = 8; i < 512; ++i) {
        crc ^= std::uint32_t(p[i]) << 24;
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc << 1) ^ ((crc & 0x80000000U) ? 0x04c11db7U : 0U);
    }
    return crc;
}

bool blockSizeValid(std::uint32_t size) {
    return size == 512 || size == 1024 || size == 2048 || size == 4096;
}

bool superPrefix(const std::uint8_t* p, std::size_t size, bool mmi, bool* big) {
    if (size < 512 || !byteOrder(p, big) || word32(p + 4, *big) != checksum(p)) return false;
    const unsigned off = mmi ? 32 : 48;
    return blockSizeValid(word32(p + off, *big)) && word32(p + off + 4, *big) &&
           word32(p + off + 12, *big);
}

std::uint64_t blockCapacity(std::uint32_t blockSize, unsigned levels) {
    std::uint64_t n = 16;
    for (unsigned i = 0; i < levels; ++i) n *= blockSize / 4;
    return n;
}

}  // namespace

class Qnx6Reader::FileStore final : public IByteStore {
public:
    FileStore(ByteStorePtr image, std::int64_t start, std::uint32_t blockSize,
              std::uint32_t blockCount, bool big, Node node, bool sparse)
        : image_(std::move(image)), start_(start), blockSize_(blockSize),
          blockCount_(blockCount), big_(big), node_(node), sparse_(sparse) {}

    std::int64_t capacity() const override { return static_cast<std::int64_t>(node_.size); }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || pos >= capacity()) return 0;
        const int wanted = static_cast<int>(std::min<std::int64_t>(count, capacity() - pos));
        int done = 0;
        while (done < wanted) {
            const std::uint64_t logical = std::uint64_t(pos) + unsigned(done);
            const unsigned within = unsigned(logical % blockSize_);
            const int length = std::min<int>(wanted - done, int(blockSize_ - within));
            std::uint32_t block;
            if (!mapBlock(logical / blockSize_, &block)) break;
            if (block == kUnused) {
                if (!sparse_) break;
                std::fill(dst + done, dst + done + length, std::uint8_t(0));
            } else if (!image_->readExactlyChecked(start_ + std::int64_t(block) * blockSize_ + within,
                                                    dst + done, length)) break;
            done += length;
        }
        return done;
    }

private:
    bool mapBlock(std::uint64_t index, std::uint32_t* result) const {
        std::uint64_t span = blockCapacity(blockSize_, node_.levels) / 16;
        const std::uint64_t slot = index / span;
        if (slot >= node_.pointers.size()) return false;
        std::uint32_t block = node_.pointers[std::size_t(slot)];
        index %= span;
        for (unsigned level = node_.levels; level && block != kUnused; --level) {
            if (block >= blockCount_) return false;
            span /= blockSize_ / 4;
            const std::uint64_t child = index / span;
            index %= span;
            std::uint8_t pointer[4];
            if (!image_->readExactlyChecked(start_ + std::int64_t(block) * blockSize_ +
                    std::int64_t(child) * 4, pointer, sizeof(pointer))) return false;
            block = word32(pointer, big_);
        }
        if (block != kUnused && block >= blockCount_) return false;
        *result = block;
        return true;
    }

    ByteStorePtr image_;
    std::int64_t start_;
    std::uint32_t blockSize_;
    std::uint32_t blockCount_;
    bool big_;
    Node node_;
    bool sparse_;
};

std::uint16_t Qnx6Reader::u16(const std::uint8_t* p) const {
    return bigEndian_ ? (std::uint16_t(p[0]) << 8) | p[1]
                      : (std::uint16_t(p[1]) << 8) | p[0];
}

std::uint32_t Qnx6Reader::u32(const std::uint8_t* p) const { return word32(p, bigEndian_); }

std::uint64_t Qnx6Reader::u64(const std::uint8_t* p) const {
    return bigEndian_ ? (std::uint64_t(u32(p)) << 32) | u32(p + 4)
                      : (std::uint64_t(u32(p + 4)) << 32) | u32(p);
}

bool Qnx6Reader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    if (!data) return false;
    bool big = false;
    return superPrefix(data, size, false, &big) || superPrefix(data, size, true, &big) ||
           (size >= 8192 + 512 && superPrefix(data + 8192, size - 8192, false, &big));
}

bool Qnx6Reader::hasHeader(const ByteStorePtr& image) {
    if (!image) return false;
    std::uint8_t header[512];
    bool big = false;
    for (const std::int64_t offset : {std::int64_t(8192), std::int64_t(0)}) {
        if (image->readExactlyChecked(offset, header, sizeof(header)) &&
            (superPrefix(header, sizeof(header), false, &big) ||
             (offset == 0 && superPrefix(header, sizeof(header), true, &big))))
            return Qnx6Reader(image).valid();
    }
    return false;
}

Qnx6Reader::Qnx6Reader(ByteStorePtr image) : image_(std::move(image)) {
    std::uint8_t first[512], second[512];
    std::int64_t offset = -1;
    bool big = false;
    if (!image_) { error_ = "Missing QNX 6 image"; return; }
    for (const std::int64_t candidate : {std::int64_t(8192), std::int64_t(0)}) {
        if (!image_->readExactlyChecked(candidate, first, sizeof(first))) continue;
        if (superPrefix(first, sizeof(first), false, &big)) {
            offset = candidate;
            break;
        }
        if (candidate == 0 && superPrefix(first, sizeof(first), true, &big)) {
            offset = candidate;
            mmi_ = true;
            break;
        }
    }
    if (offset < 0) { error_ = "Invalid QNX 6 superblock"; return; }
    bigEndian_ = big;
    const unsigned geometry = mmi_ ? 32 : 48;
    blockSize_ = u32(first + geometry);
    blockCount_ = u32(first + geometry + 12);
    inodeCount_ = u32(first + geometry + 4);
    dataOffset_ = offset + kSuperArea;
    const std::uint64_t bytes = std::uint64_t(blockCount_) * blockSize_;
    if (bytes > std::uint64_t(std::numeric_limits<std::int64_t>::max() - dataOffset_ - kSuperArea)) {
        error_ = "QNX 6 volume size overflow"; return;
    }
    const std::int64_t backup = dataOffset_ + static_cast<std::int64_t>(bytes);
    if (backup + kSuperArea > image_->capacity() ||
        !image_->readExactlyChecked(backup, second, sizeof(second)) ||
        !superPrefix(second, sizeof(second), mmi_, &big) || big != bigEndian_ ||
        u32(second + geometry) != blockSize_ || u32(second + geometry + 12) != blockCount_) {
        error_ = "Invalid QNX 6 secondary superblock"; return;
    }
    const std::uint8_t* active = u64(second + 8) > u64(first + 8) ? second : first;
    inodeCount_ = u32(active + geometry + 4);
    const unsigned roots = mmi_ ? 56 : 72;
    const auto rootNode = [this](const std::uint8_t* p) {
        Node n;
        n.size = u64(p);
        for (unsigned i = 0; i < n.pointers.size(); ++i) n.pointers[i] = u32(p + 8 + 4 * i);
        n.levels = p[72];
        return n;
    };
    const Node inodeTable = rootNode(active + roots);
    const Node longTable = rootNode(active + roots + 160);
    if (!inodeCount_ || !validNode(inodeTable) || inodeTable.size < std::uint64_t(inodeCount_) * 128 ||
        !validNode(longTable)) { error_ = "Invalid QNX 6 metadata trees"; return; }
    inodes_ = content(inodeTable, false);
    longNames_ = content(longTable, false);
    if (!readNode(1, &root_) || (root_.mode & kKindMask) != kDirectory || !root_.size ||
        root_.size % 32) { error_ = "Invalid QNX 6 root inode"; return; }
    valid_ = true;
}

std::string Qnx6Reader::friendlyName() const {
    return mmi_ ? "QNX 6 Power-Safe (MMI)" : "QNX 6 Power-Safe";
}

bool Qnx6Reader::validNode(const Node& node) const {
    if (node.levels > 5 || node.size > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
        return false;
    const std::uint64_t blocks = node.size / blockSize_ + (node.size % blockSize_ != 0);
    return blocks <= blockCapacity(blockSize_, node.levels);
}

ByteStorePtr Qnx6Reader::content(const Node& node, bool sparse) const {
    if (!validNode(node)) return {};
    return std::make_shared<FileStore>(image_, dataOffset_, blockSize_, blockCount_,
                                       bigEndian_, node, sparse);
}

bool Qnx6Reader::readNode(std::uint32_t number, Node* node) const {
    std::uint8_t data[128];
    if (!number || number > inodeCount_ || !inodes_ ||
        !inodes_->readExactlyChecked(std::int64_t(number - 1) * 128, data, sizeof(data))) return false;
    Node n;
    n.size = u64(data);
    n.mode = u16(data + 32);
    for (unsigned i = 0; i < n.pointers.size(); ++i) n.pointers[i] = u32(data + 36 + 4 * i);
    n.levels = data[100];
    const std::uint16_t kind = n.mode & kKindMask;
    if (!validNode(n) || (kind != kDirectory && kind != kRegular && kind != kSymlink &&
        kind != 0010000 && kind != 0020000 && kind != 0060000 && kind != 0140000) ||
        (kind == kDirectory && n.size % 32)) return false;
    *node = n;
    return true;
}

bool Qnx6Reader::readDirectory(const Node& node, std::vector<Item>* items) const {
    if ((node.mode & kKindMask) != kDirectory || node.size % 32) return false;
    const ByteStorePtr data = content(node, false);
    if (!data) return false;
    std::vector<std::uint8_t> block(blockSize_);
    std::set<std::string> names;
    for (std::int64_t pos = 0; pos < data->capacity();) {
        const int length = static_cast<int>(std::min<std::int64_t>(blockSize_, data->capacity() - pos));
        if (!data->readExactlyChecked(pos, block.data(), length)) return false;
        for (int at = 0; at < length; at += 32) {
            const std::uint8_t* p = block.data() + at;
            const std::uint32_t number = u32(p);
            const unsigned size = p[4];
            if (!number || !size) continue;
            std::string name;
            if (size <= 27) name.assign(reinterpret_cast<const char*>(p + 5), size);
            else if (size == 255) {
                const std::uint64_t start = std::uint64_t(u32(p + 8)) * blockSize_;
                std::uint8_t len[2];
                if (!longNames_ || start > std::uint64_t(longNames_->capacity()) ||
                    !longNames_->readExactlyChecked(static_cast<std::int64_t>(start), len, 2)) return false;
                const unsigned n = u16(len);
                if (!n || n > 510 || n + 2 > blockSize_) return false;
                std::vector<std::uint8_t> text(n);
                if (!longNames_->readExactlyChecked(static_cast<std::int64_t>(start + 2), text.data(), int(n)))
                    return false;
                name.assign(reinterpret_cast<const char*>(text.data()), n);
            } else return false;
            if (name == "." || name == "..") continue;
            if (name.find('/') != std::string::npos || name.find('\0') != std::string::npos ||
                !names.insert(name).second) return false;
            Item item;
            item.name = std::move(name);
            item.number = number;
            if (!readNode(number, &item.node)) return false;
            items->push_back(std::move(item));
        }
        pos += length;
    }
    return true;
}

std::shared_ptr<const std::vector<Qnx6Reader::Item>> Qnx6Reader::directory(
        std::uint32_t number, const Node& node) const {
    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        const auto it = directories_.find(number);
        if (it != directories_.end()) return it->second;
    }
    auto items = std::make_shared<std::vector<Item>>();
    if (!readDirectory(node, items.get())) return {};
    std::lock_guard<std::mutex> lock(cacheMutex_);
    return directories_.insert(std::make_pair(number, items)).first->second;
}

bool Qnx6Reader::resolve(const std::string& path, std::uint32_t* number, Node* node) const {
    if (!valid_) return false;
    *number = 1;
    *node = root_;
    std::set<std::uint32_t> ancestors;
    ancestors.insert(1);
    std::size_t pos = !path.empty() && path[0] == '/' ? 1 : 0;
    while (pos < path.size()) {
        const std::size_t end = path.find('/', pos);
        const std::string name = path.substr(pos, end == std::string::npos ? end : end - pos);
        const auto items = directory(*number, *node);
        if (name.empty() || !items) return false;
        const auto it = std::find_if(items->begin(), items->end(),
            [&](const Item& item) { return item.name == name; });
        if (it == items->end()) return false;
        *number = it->number;
        *node = it->node;
        if (end == std::string::npos) return true;
        if ((node->mode & kKindMask) != kDirectory || !ancestors.insert(*number).second) return false;
        pos = end + 1;
    }
    return path.empty() || path == "/";
}

bool Qnx6Reader::validateDirectory(const std::string& path) const {
    std::uint32_t number;
    Node node;
    return resolve(path, &number, &node) && bool(directory(number, node));
}

std::vector<DiscEntry> Qnx6Reader::list(const std::string& path) const {
    std::uint32_t number;
    Node node;
    std::vector<DiscEntry> entries;
    if (!resolve(path, &number, &node)) return entries;
    const auto items = directory(number, node);
    if (!items) return entries;
    for (const Item& item : *items) {
        const std::uint16_t kind = item.node.mode & kKindMask;
        DiscEntry entry(item.name, kind == kDirectory,
                        kind == kDirectory ? 0 : static_cast<std::int64_t>(item.node.size));
        if (kind == kSymlink) entry.type = "QNX6_SYMLINK";
        else if (kind != kDirectory && kind != kRegular) {
            entry.type = kind == 0010000 ? "QNX6_FIFO" : kind == 0140000 ? "QNX6_SOCKET" :
                         kind == 0020000 ? "QNX6_CHAR_DEVICE" : "QNX6_BLOCK_DEVICE";
            entry.length = 0;
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

ByteStorePtr Qnx6Reader::openFile(const std::string& path) const {
    std::uint32_t number;
    Node node;
    if (!resolve(path, &number, &node)) return {};
    const std::uint16_t kind = node.mode & kKindMask;
    if (kind == kDirectory) return {};
    if (kind != kRegular && kind != kSymlink) return std::make_shared<ZeroStore>(0);
    return content(node, kind == kRegular);
}

}  // namespace fs
}  // namespace peare

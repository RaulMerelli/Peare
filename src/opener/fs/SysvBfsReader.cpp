#include "SysvBfsReader.h"

#include <algorithm>
#include <limits>

namespace peare {
namespace fs {
namespace {

const std::uint32_t kMagic = 0x1badface;
const std::uint32_t kBlockSize = 512;
const std::uint32_t kInodeSize = 64;
const std::uint32_t kEntrySize = 16;
const std::uint32_t kRootInode = 2;
const std::uint32_t kRegular = 1;
const std::uint32_t kDirectory = 2;
const std::uint32_t kMaxLastInode = 513;

std::uint32_t word(const std::uint8_t* p, bool big) {
    if (big)
        return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
               (std::uint32_t(p[2]) << 8) | p[3];
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

bool superblock(const std::uint8_t* p, std::size_t size, bool* big,
                std::uint32_t* start, std::uint32_t* end, std::uint32_t* last) {
    if (!p || size < 40) return false;
    const bool be = word(p, false) != kMagic;
    if (word(p, be) != kMagic) return false;
    const std::uint32_t data = word(p + 4, be);
    const std::uint32_t finish = word(p + 8, be);
    if (data < kBlockSize + kInodeSize || (data - kBlockSize) % kInodeSize ||
        data > finish || (std::uint64_t(finish) + 1) % kBlockSize) return false;
    const std::uint32_t lastInode = (data - kBlockSize) / kInodeSize + 1;
    if (lastInode > kMaxLastInode) return false;
    if (big) *big = be;
    if (start) *start = data;
    if (end) *end = finish;
    if (last) *last = lastInode;
    return true;
}

}  // namespace

bool SysvBfsReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    bool big = false;
    if (!superblock(data, size, &big, nullptr, nullptr, nullptr) ||
        size < kBlockSize + kInodeSize) return false;
    const std::uint8_t* root = data + kBlockSize;
    const std::uint16_t number = big ? (std::uint16_t(root[0]) << 8) | root[1]
                                     : std::uint16_t(root[0]) | (std::uint16_t(root[1]) << 8);
    return number == kRootInode && word(root + 16, big) == kDirectory;
}

bool SysvBfsReader::hasHeader(const ByteStorePtr& image) {
    std::uint8_t header[kBlockSize + kInodeSize];
    if (!image || !image->readExactlyChecked(0, header, sizeof(header)) ||
        !hasPrefix(header, sizeof(header))) return false;
    SysvBfsReader reader(image);
    return reader.valid();
}

SysvBfsReader::SysvBfsReader(ByteStorePtr image) : image_(std::move(image)) {
    std::uint8_t header[kBlockSize];
    if (!image_ || !image_->readExactlyChecked(0, header, sizeof(header)) ||
        !superblock(header, sizeof(header), &bigEndian_, &dataStart_, &imageEnd_, &lastInode_) ||
        std::uint64_t(imageEnd_) + 1 > static_cast<std::uint64_t>(image_->capacity())) {
        error_ = "Invalid or truncated System V BFS superblock";
        return;
    }
    const char* label = reinterpret_cast<const char*>(header + 34);
    std::size_t length = 0;
    while (length < 6 && label[length] && label[length] >= 32 && label[length] <= 126) ++length;
    volumeName_.assign(label, length);
    while (!volumeName_.empty() && volumeName_.back() == ' ') volumeName_.pop_back();
    Inode root;
    if (!readInode(kRootInode, &root) || root.type != kDirectory ||
        !root.start || root.size % kEntrySize) {
        error_ = "Invalid System V BFS root directory";
        return;
    }
    valid_ = true;
}

std::string SysvBfsReader::friendlyName() const {
    return volumeName_.empty() ? "System V BFS" : "System V BFS (" + volumeName_ + ")";
}

std::uint16_t SysvBfsReader::read16(const std::uint8_t* p) const {
    return bigEndian_ ? (std::uint16_t(p[0]) << 8) | p[1]
                      : std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t SysvBfsReader::read32(const std::uint8_t* p) const {
    return word(p, bigEndian_);
}

bool SysvBfsReader::readInode(std::uint16_t number, Inode* inode) const {
    if (!image_ || !inode || number < kRootInode || number > lastInode_) return false;
    std::uint8_t data[kInodeSize];
    const std::uint32_t offset = kBlockSize + (number - kRootInode) * kInodeSize;
    if (!image_->readExactlyChecked(offset, data, sizeof(data)) || read16(data) != number)
        return false;
    Inode parsed;
    const std::uint32_t first = read32(data + 4);
    const std::uint32_t last = read32(data + 8);
    const std::uint32_t eof = read32(data + 12);
    parsed.type = read32(data + 16);
    if (parsed.type != kRegular && parsed.type != kDirectory) return false;
    if (!first) {
        if (last || (eof && eof != std::numeric_limits<std::uint32_t>::max())) return false;
    } else {
        const std::uint64_t start = std::uint64_t(first) * kBlockSize;
        const std::uint64_t limit = (std::uint64_t(last) + 1) * kBlockSize;
        const std::uint64_t dataBlock = (std::uint64_t(dataStart_) + kBlockSize - 1) / kBlockSize;
        if (first < dataBlock || last < first || start > imageEnd_ ||
            limit > std::uint64_t(imageEnd_) + 1 || std::uint64_t(eof) + 1 < start ||
            std::uint64_t(eof) + 1 > limit) return false;
        parsed.start = first;
        parsed.end = last;
        parsed.size = static_cast<std::uint32_t>(std::uint64_t(eof) + 1 - start);
    }
    *inode = parsed;
    return true;
}

void SysvBfsReader::loadRoot() const {
    Inode root;
    if (!valid_ || !readInode(kRootInode, &root)) return;
    std::uint8_t block[kBlockSize];
    for (std::uint64_t pos = 0; pos < root.size; pos += kBlockSize) {
        const int count = static_cast<int>(std::min<std::uint64_t>(kBlockSize, root.size - pos));
        if (!image_->readExactlyChecked(std::int64_t(root.start) * kBlockSize + pos, block, count))
            return;
        for (int i = 0; i < count; i += kEntrySize) {
            const std::uint16_t number = read16(block + i);
            if (!number) continue;
            const char* name = reinterpret_cast<const char*>(block + i + 2);
            std::size_t length = 0;
            while (length < 14 && name[length]) ++length;
            const std::string leaf(name, length);
            if (leaf == "." || leaf == "..") continue;
            if (leaf.empty() || leaf.find('/') != std::string::npos || files_.count(leaf)) return;
            Inode inode;
            if (number == kRootInode || !readInode(number, &inode) || inode.type != kRegular)
                return;
            files_.insert(std::make_pair(leaf, inode));
            entries_.push_back(DiscEntry(leaf, false, inode.size));
        }
    }
    rootValid_ = true;
}

bool SysvBfsReader::validateRoot() const {
    std::call_once(rootOnce_, [this] { loadRoot(); });
    return rootValid_;
}

std::vector<DiscEntry> SysvBfsReader::list(const std::string& path) const {
    if (!path.empty() && path != "/") return {};
    return validateRoot() ? entries_ : std::vector<DiscEntry>();
}

ByteStorePtr SysvBfsReader::openFile(const std::string& path) const {
    const std::string name = !path.empty() && path[0] == '/' ? path.substr(1) : path;
    if (name.empty() || name.find('/') != std::string::npos) return {};
    if (!validateRoot()) return {};
    const auto it = files_.find(name);
    if (it == files_.end()) return {};
    const Inode& inode = it->second;
    if (!inode.size) return std::make_shared<ZeroStore>(0);
    return std::make_shared<SubStore>(image_, std::int64_t(inode.start) * kBlockSize, inode.size);
}

}  // namespace fs
}  // namespace peare

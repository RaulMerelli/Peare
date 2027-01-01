#include "Jfs2Reader.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

namespace peare {
namespace fs {
namespace {

const std::uint64_t kPrimarySuper = 0x8000;
const std::uint64_t kSecondarySuper = 0xF000;
const std::size_t kSuperblockBytes = 512;
const std::size_t kInodeBytes = 512;
const std::size_t kPageBytes = 4096;
const std::size_t kInodeMapExtentsOffset = 3072;
const std::uint64_t kRootInode = 2;
const std::uint64_t kFilesetInodeMap = 16;
const std::uint8_t kTreeRoot = 0x01;
const std::uint8_t kTreeLeaf = 0x02;
const std::uint8_t kTreeInternal = 0x04;
const std::uint8_t kExtentZero = 0x08;

std::uint16_t be16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}

std::uint32_t be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
}

std::uint64_t be64(const std::uint8_t* p) {
    return (static_cast<std::uint64_t>(be32(p)) << 32) | be32(p + 4);
}

std::uint32_t log2(std::uint32_t value) {
    std::uint32_t result = 0;
    while (value > 1) { value >>= 1; ++result; }
    return result;
}

bool pxd(const std::uint8_t* p, std::uint32_t* length, std::uint64_t* address) {
    const std::uint32_t word = be32(p);
    *length = word >> 8;
    *address = (static_cast<std::uint64_t>(word & 0xFFU) << 32) | be32(p + 4);
    return *length != 0 && *address != 0;
}

void splitPath(const std::string& path, std::vector<std::string>* parts) {
    std::string part;
    for (char c : path) {
        if (c == '/' || c == '\\') {
            if (!part.empty()) { parts->push_back(part); part.clear(); }
        } else {
            part.push_back(c);
        }
    }
    if (!part.empty()) parts->push_back(part);
}

class Jfs2FileStore final : public IByteStore {
public:
    Jfs2FileStore(ByteStorePtr volume, std::uint64_t size,
                  std::vector<Jfs2Reader::Extent> extents, std::uint32_t blockSize)
        : volume_(std::move(volume)), size_(static_cast<std::int64_t>(size)),
          extents_(std::move(extents)), blockSize_(blockSize) {}

    std::int64_t capacity() const override { return size_; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!volume_ || !dst || pos < 0 || count <= 0 || pos >= size_) return 0;
        const int wanted = static_cast<int>(std::min<std::int64_t>(count, size_ - pos));
        int done = 0;
        while (done < wanted) {
            const std::uint64_t logical = static_cast<std::uint64_t>(pos + done) / blockSize_;
            const std::uint32_t inBlock = static_cast<std::uint32_t>((pos + done) % blockSize_);
            const int chunk = std::min<int>(wanted - done, static_cast<int>(blockSize_ - inBlock));
            const Jfs2Reader::Extent* found = nullptr;
            for (const Jfs2Reader::Extent& extent : extents_) {
                if (logical >= extent.logical && logical - extent.logical < extent.blocks) {
                    found = &extent;
                    break;
                }
            }
            if (!found || found->zero) {
                std::fill(dst + done, dst + done + chunk, std::uint8_t(0));
            } else {
                const std::uint64_t physical = found->physical + logical - found->logical;
                if (physical > static_cast<std::uint64_t>(INT64_MAX) / blockSize_) return done;
                const std::int64_t source = static_cast<std::int64_t>(physical * blockSize_ + inBlock);
                const int got = volume_->read(source, dst + done, chunk);
                if (got < chunk) return done + std::max(got, 0);
            }
            done += chunk;
        }
        return done;
    }

private:
    ByteStorePtr volume_;
    std::int64_t size_;
    std::vector<Jfs2Reader::Extent> extents_;
    std::uint32_t blockSize_;
};

}  // namespace

Jfs2Reader::Jfs2Reader(ByteStorePtr volume) : volume_(std::move(volume)) { parse(); }

std::int64_t Jfs2Reader::blockOffset(std::uint64_t block) const {
    if (!blockSize_ || block > static_cast<std::uint64_t>(INT64_MAX) / blockSize_) return -1;
    return static_cast<std::int64_t>(block * blockSize_);
}

void Jfs2Reader::parse() {
    if (!volume_ || volume_->capacity() < static_cast<std::int64_t>(kSecondarySuper + kSuperblockBytes)) {
        error_ = "Truncated AIX JFS2 logical volume";
        return;
    }
    std::vector<std::uint8_t> sb = volume_->readRange(static_cast<std::int64_t>(kPrimarySuper), kSuperblockBytes);
    if (sb.size() < kSuperblockBytes || std::memcmp(sb.data(), "J2FS", 4) != 0)
        sb = volume_->readRange(static_cast<std::int64_t>(kSecondarySuper), kSuperblockBytes);
    if (sb.size() < kSuperblockBytes || std::memcmp(sb.data(), "J2FS", 4) != 0) {
        error_ = "AIX JFS2 superblock not found";
        return;
    }
    if (be32(sb.data() + 4) != 2) {
        error_ = "Unsupported AIX JFS2 superblock version";
        return;
    }
    blockSize_ = be32(sb.data() + 64);
    if (blockSize_ < 512 || blockSize_ > 4096 || (blockSize_ & (blockSize_ - 1)) != 0 ||
        be32(sb.data() + 68) != log2(blockSize_) ||
        be32(sb.data() + 72) != 512 || be32(sb.data() + 76) != 9) {
        error_ = "Invalid AIX JFS2 block geometry";
        return;
    }
    const std::uint64_t sectors = be64(sb.data() + 56);
    if (!sectors || sectors > static_cast<std::uint64_t>(INT64_MAX) / 512) {
        error_ = "Invalid AIX JFS2 volume size";
        return;
    }
    volumeBytes_ = sectors * 512;
    if (volumeBytes_ > static_cast<std::uint64_t>(volume_->capacity())) {
        error_ = "AIX JFS2 volume extends beyond its logical volume";
        return;
    }
    std::uint32_t aitBlocks = 0;
    std::uint64_t aitBlock = 0;
    if (!pxd(sb.data() + 96, &aitBlocks, &aitBlock) ||
        static_cast<std::uint64_t>(aitBlocks) * blockSize_ < 32 * kInodeBytes ||
        aitBlock > static_cast<std::uint64_t>(INT64_MAX) / blockSize_) {
        error_ = "Invalid AIX JFS2 aggregate inode table extent";
        return;
    }
    aggregateInodeTableOffset_ = aitBlock * blockSize_;
    if (!loadInodeMap()) {
        error_ = "Cannot locate the AIX JFS2 fileset inode map";
        return;
    }
    const Inode root = readInode(kRootInode);
    if (!root.valid || (root.mode & 0xF000U) != 0x4000U) {
        error_ = "AIX JFS2 root inode is invalid";
        return;
    }
    std::set<std::uint64_t> visited;
    std::vector<Entry> rootEntries;
    if (!walkDirectory(std::vector<std::uint8_t>(root.bytes.begin() + 224, root.bytes.end()),
                       true, 0, &visited, &rootEntries)) {
        error_ = "AIX JFS2 root directory tree is invalid";
        return;
    }
    valid_ = true;
}

bool Jfs2Reader::loadInodeMap() {
    if (aggregateInodeTableOffset_ > static_cast<std::uint64_t>(INT64_MAX) -
                                         kFilesetInodeMap * kInodeBytes)
        return false;
    const std::uint64_t inodeOffset = aggregateInodeTableOffset_ + kFilesetInodeMap * kInodeBytes;
    const std::vector<std::uint8_t> inode = volume_->readRange(static_cast<std::int64_t>(inodeOffset), kInodeBytes);
    if (inode.size() != kInodeBytes || be64(inode.data()) != kFilesetInodeMap) return false;
    std::vector<std::uint8_t> root(inode.begin() + 224, inode.end());
    std::set<std::uint64_t> visited;
    if (!walkExtentTree(root, true, 0, &visited, &inodeMap_)) return false;
    std::sort(inodeMap_.begin(), inodeMap_.end(), [](const Extent& a, const Extent& b) {
        return a.logical < b.logical;
    });
    return !inodeMap_.empty() && inodeMap_[0].logical == 0;
}

bool Jfs2Reader::walkExtentTree(const std::vector<std::uint8_t>& node, bool root, int depth,
                                std::set<std::uint64_t>* visited,
                                std::vector<Extent>* extents) const {
    if (!visited || !extents || node.size() < 32 || depth > 12) return false;
    const std::uint8_t flags = node[16];
    const std::uint16_t next = be16(node.data() + 18);
    const std::uint16_t max = be16(node.data() + 20);
    const bool leaf = (flags & kTreeLeaf) != 0;
    if (!(flags & (kTreeLeaf | kTreeInternal)) || (root && !(flags & kTreeRoot)) ||
        next < 2 || next > max || next > node.size() / 16) return false;
    for (std::uint16_t n = 2; n < next; ++n) {
        const std::uint8_t* xad = node.data() + static_cast<std::size_t>(n) * 16;
        std::uint32_t length = 0;
        std::uint64_t physical = 0;
        if (!pxd(xad + 8, &length, &physical)) return false;
        if (leaf) {
            const std::uint64_t logical = (static_cast<std::uint64_t>(xad[3]) << 32) | be32(xad + 4);
            if (logical > volumeBytes_ / blockSize_ ||
                length > volumeBytes_ / blockSize_ - std::min(logical, volumeBytes_ / blockSize_) ||
                (!(xad[0] & kExtentZero) &&
                 (physical > volumeBytes_ / blockSize_ ||
                  length > volumeBytes_ / blockSize_ - std::min(physical, volumeBytes_ / blockSize_))))
                return false;
            extents->push_back(Extent{logical, physical, length, (xad[0] & kExtentZero) != 0});
        } else {
            if (!visited->insert(physical).second || physical > volumeBytes_ / blockSize_) return false;
            const std::int64_t offset = blockOffset(physical);
            if (offset < 0) return false;
            const std::vector<std::uint8_t> child = volume_->readRange(offset, kPageBytes);
            if (child.size() != kPageBytes || !walkExtentTree(child, false, depth + 1, visited, extents))
                return false;
        }
    }
    return true;
}

bool Jfs2Reader::mapBlock(const std::vector<Extent>& extents, std::uint64_t logical,
                          std::uint64_t* physical) const {
    for (const Extent& extent : extents) {
        if (logical >= extent.logical && logical - extent.logical < extent.blocks && !extent.zero) {
            *physical = extent.physical + logical - extent.logical;
            return true;
        }
    }
    return false;
}

Jfs2Reader::Inode Jfs2Reader::readInode(std::uint64_t number) const {
    Inode out;
    const std::uint64_t iagNo = number / 4096 + 1;
    std::uint64_t pageBlock = 0;
    const std::uint64_t pageLogical = (iagNo * kPageBytes) / blockSize_;
    if (!mapBlock(inodeMap_, pageLogical, &pageBlock)) return out;
    const std::int64_t pageOffset = blockOffset(pageBlock);
    if (pageOffset < 0) return out;
    const std::vector<std::uint8_t> iag = volume_->readRange(pageOffset, kPageBytes);
    if (iag.size() != kPageBytes) return out;
    const std::size_t pxdOffset = kInodeMapExtentsOffset + static_cast<std::size_t>((number % 4096) / 32) * 8;
    if (pxdOffset + 8 > iag.size()) return out;
    std::uint32_t extentBlocks = 0;
    std::uint64_t extentBlock = 0;
    if (!pxd(iag.data() + pxdOffset, &extentBlocks, &extentBlock) ||
        static_cast<std::uint64_t>(extentBlocks) * blockSize_ < 32 * kInodeBytes)
        return out;
    const std::uint64_t byteInExtent = (number % 32) * kInodeBytes;
    if (byteInExtent + kInodeBytes > static_cast<std::uint64_t>(extentBlocks) * blockSize_) return out;
    const std::int64_t extentOffset = blockOffset(extentBlock);
    if (extentOffset < 0 || byteInExtent > static_cast<std::uint64_t>(INT64_MAX - extentOffset)) return out;
    out.bytes = volume_->readRange(extentOffset + static_cast<std::int64_t>(byteInExtent), kInodeBytes);
    if (out.bytes.size() != kInodeBytes || be64(out.bytes.data()) != number) return Inode();
    out.number = number;
    out.size = be64(out.bytes.data() + 32);
    out.blocks = be64(out.bytes.data() + 40);
    out.links = be32(out.bytes.data() + 56);
    out.mode = be32(out.bytes.data() + 60);
    out.valid = out.links != 0;
    return out;
}

std::vector<Jfs2Reader::Extent> Jfs2Reader::readExtents(const Inode& inode) const {
    std::vector<Extent> result;
    if (!inode.valid || inode.bytes.size() != kInodeBytes) return result;
    std::set<std::uint64_t> visited;
    if (!walkExtentTree(std::vector<std::uint8_t>(inode.bytes.begin() + 224, inode.bytes.end()),
                        true, 0, &visited, &result)) result.clear();
    std::sort(result.begin(), result.end(), [](const Extent& a, const Extent& b) {
        return a.logical < b.logical;
    });
    return result;
}

bool Jfs2Reader::walkDirectory(const std::vector<std::uint8_t>& node, bool root, int depth,
                               std::set<std::uint64_t>* visited,
                               std::vector<Entry>* entries) const {
    if (!visited || !entries || node.size() < 32 || depth > 12) return false;
    const std::uint8_t flags = node[16];
    const bool leaf = (flags & kTreeLeaf) != 0;
    if (!(flags & (kTreeLeaf | kTreeInternal)) || (root && !(flags & kTreeRoot))) return false;
    const std::size_t slots = node.size() / 32;
    const std::size_t count = node[17];
    const std::size_t table = root ? 24 : static_cast<std::size_t>(node[21]) * 32;
    if (count > slots || table > node.size() || count > node.size() - table) return false;
    for (std::size_t n = 0; n < count; ++n) {
        const std::size_t slot = node[table + n];
        if (slot == 0 || slot >= slots) return false;
        const std::uint8_t* entry = node.data() + slot * 32;
        if (!leaf) {
            std::uint32_t length = 0;
            std::uint64_t block = 0;
            if (!pxd(entry, &length, &block) || !visited->insert(block).second || blockSize_ > kPageBytes)
                return false;
            const std::int64_t offset = blockOffset(block);
            if (offset < 0) return false;
            const std::size_t bytes = std::min<std::size_t>(kPageBytes,
                static_cast<std::size_t>(length) * blockSize_);
            if (bytes < 512) return false;
            const std::vector<std::uint8_t> child = volume_->readRange(offset, static_cast<std::int64_t>(bytes));
            if (child.size() != bytes || !walkDirectory(child, false, depth + 1, visited, entries)) return false;
            continue;
        }
        const std::uint64_t ino = be64(entry);
        const std::size_t nameLength = entry[9];
        if (!ino || !nameLength || nameLength > 255) return false;
        std::string name(reinterpret_cast<const char*>(entry + 10), std::min<std::size_t>(22, nameLength));
        int next = static_cast<std::int8_t>(entry[8]);
        std::set<int> used;
        used.insert(static_cast<int>(slot));
        while (name.size() < nameLength) {
            if (next <= 0 || static_cast<std::size_t>(next) >= slots || !used.insert(next).second) return false;
            const std::uint8_t* continuation = node.data() + static_cast<std::size_t>(next) * 32;
            const std::size_t take = std::min<std::size_t>(30, nameLength - name.size());
            name.append(reinterpret_cast<const char*>(continuation + 2), take);
            next = static_cast<std::int8_t>(continuation[0]);
        }
        if (name.empty() || name.find('/') != std::string::npos || name.find('\\') != std::string::npos)
            return false;
        Entry parsedEntry;
        parsedEntry.inode = ino;
        parsedEntry.name = name;
        entries->push_back(parsedEntry);
    }
    return true;
}

std::vector<Jfs2Reader::Entry> Jfs2Reader::directory(const Inode& inode) const {
    std::vector<Entry> result;
    if (!inode.valid || (inode.mode & 0xF000U) != 0x4000U) return result;
    std::set<std::uint64_t> visited;
    if (!walkDirectory(std::vector<std::uint8_t>(inode.bytes.begin() + 224, inode.bytes.end()),
                       true, 0, &visited, &result)) result.clear();
    return result;
}

bool Jfs2Reader::resolve(const std::string& path, Inode* out) const {
    Inode current = readInode(kRootInode);
    std::vector<std::string> parts;
    splitPath(path, &parts);
    for (const std::string& part : parts) {
        if ((current.mode & 0xF000U) != 0x4000U) return false;
        const std::vector<Entry> entries = directory(current);
        const auto found = std::find_if(entries.begin(), entries.end(), [&](const Entry& entry) {
            return entry.name == part;
        });
        if (found == entries.end()) return false;
        current = readInode(found->inode);
        if (!current.valid) return false;
    }
    if (out) *out = current;
    return current.valid;
}

std::vector<DiscEntry> Jfs2Reader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    if (!valid_) return result;
    Inode inode;
    if (!resolve(path, &inode) || (inode.mode & 0xF000U) != 0x4000U) return result;
    for (const Entry& entry : directory(inode)) {
        const Inode child = readInode(entry.inode);
        if (!child.valid) continue;
        const std::uint32_t type = child.mode & 0xF000U;
        if (type == 0x4000U) result.push_back(DiscEntry(entry.name, true, 0));
        else if (type == 0x8000U || type == 0xA000U) {
            if (child.size <= static_cast<std::uint64_t>(INT64_MAX))
                result.push_back(DiscEntry(entry.name, false, static_cast<std::int64_t>(child.size)));
        }
    }
    std::sort(result.begin(), result.end(), [](const DiscEntry& a, const DiscEntry& b) {
        if (a.isDirectory != b.isDirectory) return a.isDirectory > b.isDirectory;
        return a.name < b.name;
    });
    return result;
}

ByteStorePtr Jfs2Reader::openFile(const std::string& path) const {
    if (!valid_) return nullptr;
    Inode inode;
    if (!resolve(path, &inode) || ((inode.mode & 0xF000U) != 0x8000U &&
                                   (inode.mode & 0xF000U) != 0xA000U) ||
        inode.size > static_cast<std::uint64_t>(INT64_MAX)) return nullptr;
    if ((inode.mode & 0xF000U) == 0xA000U && inode.blocks == 0 && inode.size <= 256)
        return std::make_shared<MemoryStore>(inode.bytes.data() + 256, static_cast<std::size_t>(inode.size));
    const std::vector<Extent> extents = readExtents(inode);
    if (inode.size != 0 && extents.empty()) return nullptr;
    return std::make_shared<Jfs2FileStore>(volume_, inode.size, extents, blockSize_);
}

}  // namespace fs
}  // namespace peare

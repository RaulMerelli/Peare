#include "AmigaSfsReader.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <set>
#include <utility>

namespace peare {
namespace fs {
namespace {

const std::uint32_t kSfs0 = 0x53465300u;
const std::uint32_t kSfs2 = 0x53465302u;
const std::size_t kMaxMetadataChain = 1u << 20;

std::uint16_t be16(const std::uint8_t* p)
{
    return std::uint16_t((std::uint16_t(p[0]) << 8) | p[1]);
}

std::uint32_t be32(const std::uint8_t* p)
{
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
}

std::uint64_t be48(const std::uint8_t* p)
{
    return (std::uint64_t(be16(p)) << 32) | be32(p + 2);
}

bool sfsId(const std::uint8_t* p)
{
    return be32(p) == kSfs0 || be32(p) == kSfs2;
}

std::string latin1(const std::uint8_t* bytes, std::size_t length)
{
    std::string result;
    result.reserve(length * 2);
    for (std::size_t i = 0; i < length; ++i) {
        const std::uint8_t c = bytes[i];
        if (c < 0x80) result.push_back(static_cast<char>(c));
        else {
            result.push_back(static_cast<char>(0xc0 | (c >> 6)));
            result.push_back(static_cast<char>(0x80 | (c & 0x3f)));
        }
    }
    return result;
}

std::uint8_t fold(std::uint8_t c)
{
    if (c >= 'a' && c <= 'z') return static_cast<std::uint8_t>(c - 0x20);
    if (c >= 0xe0 && c <= 0xfe && c != 0xf7)
        return static_cast<std::uint8_t>(c - 0x20);
    return c;
}

bool equalName(const std::string& a, const std::string& b, bool caseSensitive)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const std::uint8_t x = static_cast<std::uint8_t>(a[i]);
        const std::uint8_t y = static_cast<std::uint8_t>(b[i]);
        if ((caseSensitive ? x : fold(x)) != (caseSensitive ? y : fold(y))) return false;
    }
    return true;
}

struct FileExtent {
    std::uint64_t offset;
    std::uint64_t length;
};

class SfsFileStore final : public IByteStore {
public:
    SfsFileStore(ByteStorePtr image, std::vector<FileExtent> extents, std::uint64_t size)
        : image_(std::move(image)), extents_(std::move(extents)), size_(size) {}

    std::int64_t capacity() const override { return static_cast<std::int64_t>(size_); }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override
    {
        if (!image_ || !dst || pos < 0 || count <= 0 || std::uint64_t(pos) >= size_) return 0;
        const std::uint64_t wanted = std::min<std::uint64_t>(std::uint64_t(count), size_ - pos);
        std::uint64_t logical = 0;
        int done = 0;
        for (const FileExtent& extent : extents_) {
            const std::uint64_t end = logical + extent.length;
            const std::uint64_t request = static_cast<std::uint64_t>(pos);
            if (request < end && request + wanted > logical) {
                const std::uint64_t first = std::max(request, logical);
                const std::uint64_t last = std::min(request + wanted, end);
                const int amount = static_cast<int>(last - first);
                const std::int64_t source = static_cast<std::int64_t>(
                    extent.offset + first - logical);
                const int got = image_->read(source, dst + done, amount);
                if (got != amount) return done + std::max(got, 0);
                done += got;
            }
            logical = end;
            if (std::uint64_t(done) == wanted) break;
        }
        return done;
    }

private:
    ByteStorePtr image_;
    std::vector<FileExtent> extents_;
    std::uint64_t size_;
};

}  // namespace

AmigaSfsReader::AmigaSfsReader(ByteStorePtr image) : image_(std::move(image))
{
    parse();
}

std::uint32_t AmigaSfsReader::detectBlockSize(const ByteStorePtr& image)
{
    if (!image || image->capacity() < 512) return 0;
    std::uint8_t root[56];
    if (!image->readExactlyChecked(0, root, sizeof(root)) || !sfsId(root)) return 0;
    const std::uint32_t blockSize = be32(root + 52);
    if (blockSize < 512 || blockSize > 32768 || (blockSize & (blockSize - 1)) ||
        std::uint64_t(blockSize) > std::uint64_t(image->capacity())) return 0;
    return blockSize;
}

bool AmigaSfsReader::readBlock(std::uint32_t block, std::vector<std::uint8_t>* data) const
{
    if (!data || !image_ || !blockSize_ || block >= totalBlocks_) return false;
    const std::uint64_t offset = std::uint64_t(block) * blockSize_;
    if (offset > std::uint64_t(image_->capacity()) ||
        blockSize_ > std::uint64_t(image_->capacity()) - offset) return false;
    data->resize(blockSize_);
    return image_->readExactlyChecked(static_cast<std::int64_t>(offset), data->data(),
                                      static_cast<int>(data->size()));
}

bool AmigaSfsReader::readMetadata(std::uint32_t block, const char* id,
                                  std::vector<std::uint8_t>* data) const
{
    if (!readBlock(block, data) || std::memcmp(data->data(), id, 4) != 0 ||
        be32(data->data() + 8) != block) return false;
    std::uint32_t sum = sfs2_ ? 2u : 1u;
    for (std::size_t i = 0; i < data->size(); i += 4) sum += be32(data->data() + i);
    return sum == 0;
}

void AmigaSfsReader::parse()
{
    const std::uint32_t detected = detectBlockSize(image_);
    if (!detected) {
        error_ = "Not an SFS0 or SFS2 volume";
        return;
    }
    blockSize_ = detected;
    std::vector<std::uint8_t> root;
    root.resize(blockSize_);
    if (!image_->readExactlyChecked(0, root.data(), static_cast<int>(root.size()))) {
        error_ = "SFS root block is truncated";
        return;
    }
    const std::uint32_t id = be32(root.data());
    sfs2_ = id == kSfs2;
    const std::uint32_t checksumBias = sfs2_ ? 2u : 1u;
    const std::uint16_t expectedVersion = sfs2_ ? 4 : 3;
    totalBlocks_ = be32(root.data() + 48);
    if (be16(root.data() + 12) != expectedVersion || totalBlocks_ < 40 ||
        be32(root.data() + 52) != blockSize_ ||
        std::uint64_t(totalBlocks_) * blockSize_ > std::uint64_t(image_->capacity())) {
        error_ = "Invalid SFS version or volume geometry";
        return;
    }
    const std::uint64_t firstByte = (std::uint64_t(be32(root.data() + 32)) << 32) |
                                    be32(root.data() + 36);
    const std::uint64_t lastByte = (std::uint64_t(be32(root.data() + 40)) << 32) |
                                   be32(root.data() + 44);
    if (lastByte <= firstByte || lastByte - firstByte != std::uint64_t(totalBlocks_) * blockSize_) {
        error_ = "Invalid SFS byte geometry";
        return;
    }
    std::uint32_t sum = checksumBias;
    for (std::size_t i = 0; i < root.size(); i += 4) sum += be32(root.data() + i);
    if (sum != 0 || be32(root.data() + 8) != 0) {
        error_ = "Invalid SFS root checksum";
        return;
    }
    sfs2_ = id == kSfs2;
    const std::uint32_t lastBlock = totalBlocks_ - 1;
    std::vector<std::uint8_t> backup;
    if (!readBlock(lastBlock, &backup) || be32(backup.data()) != id ||
        be32(backup.data() + 8) != lastBlock) {
        error_ = "SFS backup root block is missing";
        return;
    }
    sum = checksumBias;
    for (std::size_t i = 0; i < backup.size(); i += 4) sum += be32(backup.data() + i);
    if (sum != 0) {
        error_ = "Invalid SFS backup root checksum";
        return;
    }
    const std::uint32_t bitmapBase = be32(root.data() + 96);
    const std::uint32_t adminContainer = be32(root.data() + 100);
    rootContainer_ = be32(root.data() + 104);
    extentRoot_ = be32(root.data() + 108);
    const std::uint32_t objectNodeRoot = be32(root.data() + 112);
    if (!bitmapBase || !adminContainer || !rootContainer_ || !extentRoot_ || !objectNodeRoot) {
        error_ = "Invalid SFS root metadata pointers";
        return;
    }
    caseSensitive_ = (root[20] & 0x80) != 0;
    if (!readObject(rootContainer_, 24, &root_, nullptr) || !(root_.bits & 0x80) ||
        root_.node != 1) {
        error_ = "SFS root directory record is invalid";
        return;
    }
    friendly_ = sfs2_ ? "Amiga SmartFilesystem 2 (SFS2) volume" :
                        "Amiga SmartFilesystem (SFS0) volume";
    valid_ = true;
}

bool AmigaSfsReader::readObject(std::uint32_t container, std::size_t offset, Object* object,
                                std::size_t* recordLength) const
{
    if (!object) return false;
    std::vector<std::uint8_t> block;
    if (!readMetadata(container, "OBJC", &block) || offset < 24 || offset >= block.size())
        return false;
    const std::size_t headerSize = sfs2_ ? 27 : 25;
    if (offset + headerSize + 2 > block.size()) return false;
    const std::size_t nameStart = offset + headerSize;
    const std::uint8_t* nameEnd = static_cast<const std::uint8_t*>(
        std::memchr(block.data() + nameStart, 0, block.size() - nameStart));
    if (!nameEnd || nameEnd == block.data() + nameStart) return false;
    const std::size_t commentStart = static_cast<std::size_t>(nameEnd - block.data()) + 1;
    const std::uint8_t* commentEnd = static_cast<const std::uint8_t*>(
        std::memchr(block.data() + commentStart, 0, block.size() - commentStart));
    if (!commentEnd) return false;
    const std::size_t end = static_cast<std::size_t>(commentEnd - block.data()) + 1;
    const std::size_t length = end - offset + ((end - offset) & 1);
    if (length > block.size() - offset) return false;
    object->node = be32(block.data() + offset + 4);
    object->data = be32(block.data() + offset + 12);
    object->bits = block[offset + (sfs2_ ? 26 : 24)];
    object->name = latin1(block.data() + nameStart,
                          static_cast<std::size_t>(nameEnd - (block.data() + nameStart)));
    if ((object->bits & 0x80) && !(object->bits & 0x40)) {
        object->firstDirectoryBlock = be32(block.data() + offset + 16);
        object->size = 0;
    } else {
        object->firstDirectoryBlock = 0;
        object->size = sfs2_ ? be48(block.data() + offset + 16) : be32(block.data() + offset + 16);
    }
    if (!object->node || object->name.empty() || object->name == "." || object->name == "..")
        return false;
    if (recordLength) *recordLength = length;
    return true;
}

bool AmigaSfsReader::directory(const Object& dir, std::vector<Object>* entries) const
{
    if (!entries || !(dir.bits & 0x80) || (dir.bits & 0x40)) return false;
    entries->clear();
    std::set<std::uint32_t> seen;
    std::uint32_t blockNumber = dir.firstDirectoryBlock;
    std::uint32_t previous = 0;
    while (blockNumber) {
        if (seen.size() >= kMaxMetadataChain || !seen.insert(blockNumber).second) return false;
        std::vector<std::uint8_t> block;
        if (!readMetadata(blockNumber, "OBJC", &block) || be32(block.data() + 12) != dir.node ||
            be32(block.data() + 20) != previous) return false;
        std::size_t offset = 24;
        const std::size_t limit = block.size() - ((sfs2_ ? 27 : 25) + 1) - 2;
        while (offset < limit && block[offset + (sfs2_ ? 27 : 25)] != 0) {
            Object object;
            std::size_t length = 0;
            if (!readObject(blockNumber, offset, &object, &length) || length > limit - offset)
                return false;
            entries->push_back(object);
            offset += length;
        }
        previous = blockNumber;
        blockNumber = be32(block.data() + 16);
    }
    return true;
}

bool AmigaSfsReader::findDirectory(const std::string& path, Object* dir) const
{
    if (!dir) return false;
    *dir = root_;
    std::size_t start = 0;
    while (start < path.size()) {
        while (start < path.size() && (path[start] == '/' || path[start] == '\\')) ++start;
        if (start == path.size()) break;
        const std::size_t end = path.find_first_of("/\\", start);
        const std::string part = path.substr(start,
            end == std::string::npos ? std::string::npos : end - start);
        std::vector<Object> entries;
        if (!directory(*dir, &entries)) return false;
        bool found = false;
        for (const Object& entry : entries) {
            if ((entry.bits & 0x80) && !(entry.bits & 0x40) &&
                equalName(entry.name, part, caseSensitive_)) {
                *dir = entry;
                found = true;
                break;
            }
        }
        if (!found) return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

bool AmigaSfsReader::findObject(const std::string& path, Object* object) const
{
    if (!object) return false;
    const std::size_t slash = path.find_last_of("/\\");
    const std::string parent = slash == std::string::npos ? std::string() : path.substr(0, slash);
    const std::string leaf = slash == std::string::npos ? path : path.substr(slash + 1);
    Object dir;
    if (leaf.empty() || !findDirectory(parent, &dir)) return false;
    std::vector<Object> entries;
    if (!directory(dir, &entries)) return false;
    for (const Object& entry : entries)
        if (equalName(entry.name, leaf, caseSensitive_)) { *object = entry; return true; }
    return false;
}

std::vector<DiscEntry> AmigaSfsReader::list(const std::string& dirPath) const
{
    std::vector<DiscEntry> result;
    Object dir;
    if (!valid_ || !findDirectory(dirPath, &dir)) return result;
    std::vector<Object> entries;
    if (!directory(dir, &entries)) return result;
    for (const Object& object : entries) {
        if (object.bits & 0x40) continue;
        const bool isDirectory = (object.bits & 0x80) != 0;
        result.emplace_back(object.name, isDirectory,
                            isDirectory ? 0 : static_cast<std::int64_t>(object.size));
    }
    return result;
}

bool AmigaSfsReader::loadExtents() const
{
    if (extentsLoaded_) return extentsValid_;
    extentsLoaded_ = true;
    std::set<std::uint32_t> visited;
    std::vector<std::uint32_t> pending(1, extentRoot_);
    while (!pending.empty()) {
        const std::uint32_t blockNumber = pending.back();
        pending.pop_back();
        if (visited.size() >= kMaxMetadataChain || !visited.insert(blockNumber).second) return false;
        std::vector<std::uint8_t> block;
        if (!readMetadata(blockNumber, "BNDC", &block)) return false;
        const std::uint16_t count = be16(block.data() + 12);
        const bool leaf = block[14] != 0;
        const std::uint8_t nodeSize = block[15];
        const std::uint8_t expectedSize = leaf ? (sfs2_ ? 16 : 14) : 8;
        const std::size_t capacity = (blockSize_ - 16) / expectedSize;
        if (nodeSize != expectedSize || count > capacity) return false;
        std::uint32_t lastKey = 0;
        for (std::uint16_t i = 0; i < count; ++i) {
            const std::size_t offset = 16 + std::size_t(i) * nodeSize;
            const std::uint32_t key = be32(block.data() + offset);
            if (i && key <= lastKey) return false;
            lastKey = key;
            if (leaf) {
                Extent extent;
                extent.next = be32(block.data() + offset + 4);
                extent.previous = be32(block.data() + offset + 8);
                extent.blocks = sfs2_ ? be32(block.data() + offset + 12) :
                                        be16(block.data() + offset + 12);
                if (!extent.blocks || key >= totalBlocks_ || extent.blocks > totalBlocks_ - key ||
                    !extents_.insert(std::make_pair(key, extent)).second) return false;
            } else {
                const std::uint32_t child = be32(block.data() + offset + 4);
                if (!child || child >= totalBlocks_) return false;
                pending.push_back(child);
            }
        }
    }
    extentsValid_ = true;
    return true;
}

ByteStorePtr AmigaSfsReader::openFile(const std::string& path) const
{
    if (!valid_) return nullptr;
    Object object;
    if (!findObject(path, &object) || (object.bits & (0x80 | 0x40))) return nullptr;
    std::vector<FileExtent> fileExtents;
    if (!object.size) return std::make_shared<SfsFileStore>(image_, std::move(fileExtents), 0);
    if (!object.data || !loadExtents()) return nullptr;
    const std::uint64_t neededBlocks = (object.size + blockSize_ - 1) / blockSize_;
    std::uint64_t storedBlocks = 0;
    std::uint32_t key = object.data;
    std::uint32_t previous = 0;
    std::set<std::uint32_t> seen;
    while (key) {
        std::map<std::uint32_t, Extent>::const_iterator found = extents_.find(key);
        if (seen.size() >= kMaxMetadataChain || !seen.insert(key).second || found == extents_.end())
            return nullptr;
        const Extent& extent = found->second;
        if (previous && extent.previous != previous) return nullptr;
        const std::uint64_t remaining = object.size -
            std::min<std::uint64_t>(object.size, storedBlocks * blockSize_);
        const std::uint64_t length = std::min<std::uint64_t>(
            std::uint64_t(extent.blocks) * blockSize_, remaining);
        const std::uint64_t offset = std::uint64_t(key) * blockSize_;
        if (offset > std::uint64_t(image_->capacity()) ||
            length > std::uint64_t(image_->capacity()) - offset) return nullptr;
        fileExtents.push_back({offset, length});
        storedBlocks += extent.blocks;
        previous = key;
        key = extent.next;
        if (storedBlocks > neededBlocks) return nullptr;
    }
    if (storedBlocks != neededBlocks) return nullptr;
    return std::make_shared<SfsFileStore>(image_, std::move(fileExtents), object.size);
}

}  // namespace fs
}  // namespace peare

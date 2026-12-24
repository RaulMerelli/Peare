#include "Pfs3Reader.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <set>
#include <utility>

#include "DiscStore.h"

namespace peare {
namespace fs {
namespace {

const std::uint32_t kModeSplitAnodes = 1u << 1;
const std::uint32_t kModeExtension = 1u << 5;
const std::uint32_t kModeSuperIndex = 1u << 7;
const std::uint32_t kRootAnode = 5;
const std::int8_t kFile = -3;
const std::int8_t kDirectory = 2;
const std::uint64_t kMaxBlocks = 1ull << 32;
const std::size_t kMaxChain = 1u << 20;

std::uint16_t be16(const std::uint8_t* p)
{
    return std::uint16_t((std::uint16_t(p[0]) << 8) | p[1]);
}

std::uint32_t be32(const std::uint8_t* p)
{
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
}

bool pfsId(const std::uint8_t* p)
{
    return p && std::memcmp(p, "PFS", 3) == 0 && (p[3] == 1 || p[3] == 2);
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

bool equalName(const std::string& a, const std::string& b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char x = static_cast<unsigned char>(a[i]);
        unsigned char y = static_cast<unsigned char>(b[i]);
        if (x >= 'a' && x <= 'z') x = static_cast<unsigned char>(x - 'a' + 'A');
        if (y >= 'a' && y <= 'z') y = static_cast<unsigned char>(y - 'a' + 'A');
        if (x != y) return false;
    }
    return true;
}

struct FileExtent {
    std::uint64_t offset;
    std::uint64_t length;
};

class PfsFileStore final : public IByteStore {
public:
    PfsFileStore(ByteStorePtr image, std::vector<FileExtent> extents, std::uint64_t size)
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

Pfs3Reader::Pfs3Reader(ByteStorePtr image, std::uint32_t sectorSize)
    : image_(std::move(image)), sectorSize_(sectorSize ? sectorSize : detectSectorSize(image_))
{
    parse();
}

std::uint32_t Pfs3Reader::detectSectorSize(const ByteStorePtr& image)
{
    if (!image || image->capacity() < 2048) return 0;
    std::uint8_t boot[4];
    if (!image->readExactlyChecked(0, boot, sizeof(boot)) || !pfsId(boot)) return 0;
    for (std::uint32_t sector = 512; sector <= 4096; sector *= 2) {
        std::uint8_t root[4];
        const std::uint64_t offset = std::uint64_t(sector) * 2;
        if (offset + sizeof(root) > std::uint64_t(image->capacity())) continue;
        if (image->readExactlyChecked(static_cast<std::int64_t>(offset), root, sizeof(root)) &&
            pfsId(root)) return sector;
    }
    return 0;
}

bool Pfs3Reader::readReserved(std::uint32_t block, std::vector<std::uint8_t>* data) const
{
    if (!data || !image_ || block > lastReserved_ || reservedCluster_ == 0) return false;
    const std::uint64_t offset = std::uint64_t(block) * sectorSize_;
    if (offset > std::uint64_t(image_->capacity()) ||
        reservedSize_ > std::uint64_t(image_->capacity()) - offset) return false;
    data->resize(reservedSize_);
    return image_->readExactlyChecked(static_cast<std::int64_t>(offset), data->data(),
                                      static_cast<int>(data->size()));
}

void Pfs3Reader::parse()
{
    if (!image_ || !sectorSize_ || image_->capacity() % sectorSize_ != 0 ||
        std::uint64_t(image_->capacity()) / sectorSize_ > kMaxBlocks) {
        error_ = "Not a supported PFS3 volume";
        return;
    }
    std::uint8_t root[1024];
    const std::uint64_t rootOffset = std::uint64_t(sectorSize_) * 2;
    if (rootOffset + sizeof(root) > std::uint64_t(image_->capacity()) ||
        !image_->readExactlyChecked(static_cast<std::int64_t>(rootOffset), root, sizeof(root)) ||
        !pfsId(root)) {
        error_ = "PFS3 root block is missing";
        return;
    }
    const std::uint32_t options = be32(root + 4);
    splitAnodes_ = (options & kModeSplitAnodes) != 0;
    hasSuperIndex_ = (options & kModeSuperIndex) != 0;
    lastReserved_ = be32(root + 52);
    firstReserved_ = be32(root + 56);
    reservedSize_ = be16(root + 64);
    if (reservedSize_ < 1024 || reservedSize_ > 4096 || reservedSize_ % sectorSize_ != 0 ||
        firstReserved_ > lastReserved_ || lastReserved_ >= std::uint64_t(image_->capacity()) / sectorSize_) {
        error_ = "Invalid PFS3 reserved area";
        return;
    }
    reservedCluster_ = reservedSize_ / sectorSize_;
    diskBlocks_ = be32(root + 84);
    if (!diskBlocks_ || diskBlocks_ > std::uint64_t(image_->capacity()) / sectorSize_) {
        error_ = "Invalid PFS3 volume size";
        return;
    }
    anodesPerBlock_ = (reservedSize_ - 16) / 12;
    indexesPerBlock_ = (reservedSize_ - 12) / 4;
    if (!anodesPerBlock_ || !indexesPerBlock_) {
        error_ = "Invalid PFS3 block geometry";
        return;
    }
    if (hasSuperIndex_) {
        std::vector<std::uint8_t> extension;
        const std::uint32_t extBlock = be32(root + 88);
        if (!(options & kModeExtension) || !extBlock || !readReserved(extBlock, &extension)) {
            error_ = "PFS3 superindex extension is unavailable";
            return;
        }
        superIndexBlocks_.reserve(16);
        for (std::size_t i = 0; i < 16; ++i)
            superIndexBlocks_.push_back(be32(extension.data() + 64 + i * 4));
    } else {
        anodeIndex_.reserve(99);
        for (std::size_t i = 0; i < 99; ++i) anodeIndex_.push_back(be32(root + 116 + i * 4));
    }
    Anode rootAnode;
    if (!readAnode(kRootAnode, &rootAnode) || !rootAnode.block) {
        error_ = "PFS3 root directory anode is invalid";
        return;
    }
    friendly_ = "Amiga PFS3 volume";
    valid_ = true;
}

bool Pfs3Reader::readAnode(std::uint32_t number, Anode* anode) const
{
    if (!anode) return false;
    std::uint32_t sequence = 0;
    std::uint32_t slot = 0;
    if (splitAnodes_) {
        sequence = number >> 16;
        slot = number & 0xffff;
    } else {
        sequence = number / anodesPerBlock_;
        slot = number % anodesPerBlock_;
    }
    if (slot >= anodesPerBlock_) return false;
    const std::uint32_t indexSequence = sequence / indexesPerBlock_;
    const std::uint32_t indexSlot = sequence % indexesPerBlock_;
    std::uint32_t indexBlock = 0;
    if (hasSuperIndex_) {
        const std::uint32_t superSequence = indexSequence / indexesPerBlock_;
        const std::uint32_t superSlot = indexSequence % indexesPerBlock_;
        if (superSequence >= superIndexBlocks_.size() || !superIndexBlocks_[superSequence]) return false;
        std::vector<std::uint8_t> super;
        if (!readReserved(superIndexBlocks_[superSequence], &super)) return false;
        indexBlock = be32(super.data() + 12 + superSlot * 4);
    } else {
        if (indexSequence >= anodeIndex_.size()) return false;
        indexBlock = anodeIndex_[indexSequence];
    }
    if (!indexBlock) return false;
    std::vector<std::uint8_t> index;
    if (!readReserved(indexBlock, &index) || be16(index.data()) != 0x4942) return false;
    const std::uint32_t block = be32(index.data() + 12 + indexSlot * 4);
    if (!block) return false;
    std::vector<std::uint8_t> data;
    if (!readReserved(block, &data) || be16(data.data()) != 0x4142 ||
        be32(data.data() + 8) != sequence) return false;
    const std::uint64_t offset = 16ull + std::uint64_t(slot) * 12;
    if (offset + 12 > data.size()) return false;
    anode->clusterSize = be32(data.data() + offset);
    anode->block = be32(data.data() + offset + 4);
    anode->next = be32(data.data() + offset + 8);
    return true;
}

bool Pfs3Reader::directory(std::uint32_t head, std::vector<Object>* objects) const
{
    if (!objects) return false;
    objects->clear();
    std::set<std::uint32_t> seen;
    std::uint32_t current = head;
    while (current) {
        if (seen.size() >= kMaxChain || !seen.insert(current).second) return false;
        Anode anode;
        if (!readAnode(current, &anode) || !anode.block || !anode.clusterSize ||
            anode.block > diskBlocks_ ||
            std::uint64_t(anode.clusterSize) * reservedCluster_ > diskBlocks_ - anode.block) return false;
        for (std::uint32_t cluster = 0; cluster < anode.clusterSize; ++cluster) {
            std::vector<std::uint8_t> block;
            const std::uint64_t blockNumber = std::uint64_t(anode.block) +
                std::uint64_t(cluster) * reservedCluster_;
            if (blockNumber > 0xffffffffu ||
                !readReserved(static_cast<std::uint32_t>(blockNumber), &block) ||
                be16(block.data()) != 0x4442 ||
                be32(block.data() + 12) != head) return false;
            std::size_t offset = 20;
            while (offset < block.size() && block[offset]) {
                const std::size_t length = block[offset];
                if (length < 20 || (length & 1) || length > block.size() - offset) return false;
                const std::int8_t type = static_cast<std::int8_t>(block[offset + 1]);
                const std::uint8_t nameLength = block[offset + 17];
                if (18u + nameLength + 1u > length) return false;
                const std::size_t noteLengthOffset = offset + 18 + nameLength;
                const std::uint8_t noteLength = block[noteLengthOffset];
                if (18u + nameLength + 1u + noteLength > length) return false;
                Object object;
                object.type = type;
                object.anode = be32(block.data() + offset + 2);
                object.size = be32(block.data() + offset + 6);
                object.name = latin1(block.data() + offset + 18, nameLength);
                if (object.name.empty() || object.name == "." || object.name == "..") return false;
                if (type == kFile || type == kDirectory) objects->push_back(object);
                offset += length;
            }
        }
        current = anode.next;
    }
    return true;
}

bool Pfs3Reader::findDirectory(const std::string& path, std::uint32_t* head) const
{
    if (!head) return false;
    *head = kRootAnode;
    std::size_t start = 0;
    std::set<std::uint32_t> visited;
    visited.insert(*head);
    while (start < path.size()) {
        while (start < path.size() && path[start] == '/') ++start;
        if (start == path.size()) break;
        const std::size_t end = path.find('/', start);
        const std::string part = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
        std::vector<Object> entries;
        if (!directory(*head, &entries)) return false;
        bool found = false;
        for (const Object& object : entries) {
            if (object.type == kDirectory && equalName(object.name, part)) {
                if (!visited.insert(object.anode).second) return false;
                *head = object.anode;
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

bool Pfs3Reader::findObject(const std::string& path, Object* object) const
{
    if (!object) return false;
    const std::size_t slash = path.find_last_of('/');
    const std::string parent = slash == std::string::npos ? std::string() : path.substr(0, slash);
    const std::string leaf = slash == std::string::npos ? path : path.substr(slash + 1);
    std::uint32_t head = 0;
    if (leaf.empty() || !findDirectory(parent, &head)) return false;
    std::vector<Object> entries;
    if (!directory(head, &entries)) return false;
    for (const Object& entry : entries)
        if (equalName(entry.name, leaf)) { *object = entry; return true; }
    return false;
}

std::vector<DiscEntry> Pfs3Reader::list(const std::string& dirPath) const
{
    std::vector<DiscEntry> result;
    std::uint32_t head = 0;
    if (!valid_ || !findDirectory(dirPath, &head)) return result;
    std::vector<Object> entries;
    if (!directory(head, &entries)) return result;
    for (const Object& object : entries) {
        const bool isDirectory = object.type == kDirectory;
        result.emplace_back(object.name, isDirectory, object.size);
    }
    return result;
}

ByteStorePtr Pfs3Reader::openFile(const std::string& path) const
{
    if (!valid_) return nullptr;
    Object object;
    if (!findObject(path, &object) || object.type != kFile) return nullptr;
    std::vector<FileExtent> extents;
    std::set<std::uint32_t> seen;
    std::uint32_t current = object.anode;
    std::uint64_t stored = 0;
    while (current && stored < object.size) {
        if (seen.size() >= kMaxChain || !seen.insert(current).second) return nullptr;
        Anode anode;
        if (!readAnode(current, &anode) || !anode.clusterSize ||
            anode.block > diskBlocks_ ||
            std::uint64_t(anode.clusterSize) * reservedCluster_ > diskBlocks_ - anode.block) return nullptr;
        const std::uint64_t length = std::min<std::uint64_t>(
            std::uint64_t(anode.clusterSize) * reservedSize_, object.size - stored);
        const std::uint64_t offset = std::uint64_t(anode.block) * sectorSize_;
        if (offset > std::uint64_t(image_->capacity()) ||
            length > std::uint64_t(image_->capacity()) - offset) return nullptr;
        extents.push_back({offset, length});
        stored += length;
        current = anode.next;
    }
    if (stored != object.size || current) return nullptr;
    return std::make_shared<PfsFileStore>(image_, std::move(extents), object.size);
}

}  // namespace fs
}  // namespace peare

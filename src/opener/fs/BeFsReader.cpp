#include "BeFsReader.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <set>

namespace peare {
namespace fs {
namespace {

const std::uint64_t kSuperBlockOffset = 512;
const std::uint32_t kSuperMagic1 = 0x42465331u;
const std::uint32_t kSuperMagic2 = 0xdd121031u;
const std::uint32_t kSuperMagic3 = 0x15b6830eu;
const std::uint32_t kByteOrderLittle = 0x42494745u;
const std::uint32_t kInodeMagic = 0x3bbe0ad9u;
const std::uint32_t kTreeMagic = 0x69f6c2e8u;
const std::uint64_t kTreeNull = std::numeric_limits<std::uint64_t>::max();
const std::size_t kMaxTreeNodes = 1u << 20;
const std::size_t kMaxRunPointers = 1u << 20;

std::uint16_t word16(const std::uint8_t* p, bool big)
{
    return big ? (std::uint16_t(p[0]) << 8) | p[1]
               : std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t word32(const std::uint8_t* p, bool big)
{
    return big ? (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
                     (std::uint32_t(p[2]) << 8) | p[3]
               : std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
                     (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t word64(const std::uint8_t* p, bool big)
{
    return big ? (std::uint64_t(word32(p, true)) << 32) | word32(p + 4, true)
               : std::uint64_t(word32(p, false)) | (std::uint64_t(word32(p + 4, false)) << 32);
}

bool superblock(const std::uint8_t* data, std::size_t size, std::uint64_t offset,
                bool* bigEndian)
{
    if (!data || offset > size || size - static_cast<std::size_t>(offset) < 132) return false;
    const std::uint8_t* p = data + offset;
    bool big = false;
    if (std::memcmp(p + 32, "BFS1", 4) == 0) big = true;
    else if (std::memcmp(p + 32, "1SFB", 4) != 0) return false;
    if (word32(p + 32, big) != kSuperMagic1 ||
        word32(p + 36, big) != kByteOrderLittle ||
        word32(p + 68, big) != kSuperMagic2 ||
        word32(p + 112, big) != kSuperMagic3) return false;
    const std::uint32_t blockSize = word32(p + 40, big);
    const std::uint32_t shift = word32(p + 44, big);
    const std::uint64_t blocks = word64(p + 48, big);
    const std::uint32_t agShift = word32(p + 76, big);
    const std::uint32_t groups = word32(p + 80, big);
    const std::uint32_t blocksPerGroup = word32(p + 72, big);
    if (blockSize < 1024 || blockSize > 8192 || (blockSize & (blockSize - 1)) ||
        shift < 10 || shift > 13 || (std::uint32_t(1) << shift) != blockSize ||
        word32(p + 64, big) != blockSize || blocks < 10 || agShift < 1 || agShift > 16 ||
        !blocksPerGroup || groups == 0 ||
        groups != (blocks + (std::uint64_t(1) << agShift) - 1) /
                      (std::uint64_t(1) << agShift)) return false;
    if (bigEndian) *bigEndian = big;
    return true;
}

std::uint64_t aligned8(std::uint64_t value)
{
    return (value + 7) & ~std::uint64_t(7);
}

std::vector<std::string> components(const std::string& path)
{
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < path.size()) {
        while (start < path.size() && path[start] == '/') ++start;
        if (start == path.size()) break;
        const std::size_t end = path.find('/', start);
        const std::string part = path.substr(start, end == std::string::npos
                                                       ? std::string::npos : end - start);
        if (!part.empty() && part != ".") {
            if (part == "..") return {};
            out.push_back(part);
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

}  // namespace

BeFsReader::BeFsReader(ByteStorePtr image) : image_(std::move(image))
{
    parse();
}

bool BeFsReader::hasPrefix(const std::uint8_t* data, std::size_t size)
{
    return superblock(data, size, 0, nullptr) ||
           superblock(data, size, kSuperBlockOffset, nullptr);
}

bool BeFsReader::hasHeader(const ByteStorePtr& image)
{
    std::uint8_t prefix[kSuperBlockOffset + 512];
    if (!image || !image->readExactlyChecked(0, prefix, sizeof(prefix)) ||
        !hasPrefix(prefix, sizeof(prefix))) return false;
    BeFsReader reader(image);
    return reader.valid();
}

std::string BeFsReader::friendlyName() const
{
    return volumeName_.empty() ? "Be File System (BeFS)" : "Be File System (BeFS: " + volumeName_ + ")";
}

bool BeFsReader::readRun(const std::uint8_t* p, Run* run) const
{
    if (!p || !run) return false;
    run->group = read32(p);
    run->start = read16(p + 4);
    run->length = read16(p + 6);
    if (!run->length) return run->group == 0 && run->start == 0;
    if (run->group >= allocationGroups_ ||
        std::uint32_t(run->start) + run->length > (std::uint32_t(1) << allocationGroupShift_))
        return false;
    const std::uint64_t first = (std::uint64_t(run->group) << allocationGroupShift_) + run->start;
    return first < blockCount_ && run->length <= blockCount_ - first;
}

bool BeFsReader::runOffset(const Run& run, std::uint64_t* offset) const
{
    if (!offset || !run.length || run.group >= allocationGroups_ ||
        std::uint32_t(run.start) + run.length > (std::uint32_t(1) << allocationGroupShift_))
        return false;
    const std::uint64_t block = (std::uint64_t(run.group) << allocationGroupShift_) + run.start;
    if (block >= blockCount_ || run.length > blockCount_ - block ||
        block > std::numeric_limits<std::uint64_t>::max() / blockSize_) return false;
    *offset = block * blockSize_;
    return *offset <= std::uint64_t(image_->capacity()) &&
           std::uint64_t(run.length) * blockSize_ <=
               std::uint64_t(image_->capacity()) - *offset;
}

void BeFsReader::parse()
{
    std::uint8_t prefix[kSuperBlockOffset + 512];
    if (!image_ || image_->capacity() < 132 ||
        !image_->readExactlyChecked(0, prefix,
            static_cast<int>(std::min<std::int64_t>(image_->capacity(), sizeof(prefix))))) {
        error_ = "Not a supported BeFS volume or truncated superblock";
        return;
    }
    std::size_t readSize = static_cast<std::size_t>(std::min<std::int64_t>(image_->capacity(), sizeof(prefix)));
    if (superblock(prefix, readSize, 0, &bigEndian_)) superOffset_ = 0;
    else if (superblock(prefix, readSize, kSuperBlockOffset, &bigEndian_))
        superOffset_ = kSuperBlockOffset;
    else {
        error_ = "Not a supported BeFS volume or truncated superblock";
        return;
    }
    const std::uint8_t* super = prefix + superOffset_;
    blockSize_ = read32(super + 40);
    blockShift_ = read32(super + 44);
    blockCount_ = read64(super + 48);
    allocationGroupShift_ = read32(super + 76);
    allocationGroups_ = read32(super + 80);
    Run root;
    if (!readRun(super + 116, &root)) {
        error_ = "Invalid BeFS root inode address";
        return;
    }
    rootBlock_ = (std::uint64_t(root.group) << allocationGroupShift_) + root.start;
    const std::size_t nameLength = std::find(super, super + 32, 0) - super;
    volumeName_.assign(reinterpret_cast<const char*>(super), nameLength);
    const std::uint64_t start = superOffset_;
    if (blockCount_ > (std::numeric_limits<std::uint64_t>::max() - start) / blockSize_ ||
        blockCount_ * blockSize_ > std::uint64_t(image_->capacity()) || root.length != 1) {
        error_ = "BeFS volume geometry exceeds the image";
        return;
    }
    Inode inode;
    std::vector<DiscEntry> rootEntries;
    std::map<std::string, std::uint64_t> rootChildren;
    if (!readInode(rootBlock_, &inode) || (inode.mode & 0170000u) != 0040000u ||
        !directory(inode, &rootEntries, &rootChildren)) {
        error_ = "Invalid BeFS root directory inode";
        return;
    }
    valid_ = true;
}

std::uint16_t BeFsReader::read16(const std::uint8_t* data) const
{
    return word16(data, bigEndian_);
}

std::uint32_t BeFsReader::read32(const std::uint8_t* data) const
{
    return word32(data, bigEndian_);
}

std::uint64_t BeFsReader::read64(const std::uint8_t* data) const
{
    return word64(data, bigEndian_);
}

bool BeFsReader::readInode(std::uint64_t block, Inode* inode) const
{
    if (!inode || block >= blockCount_ || block > std::uint64_t(image_->capacity()) / blockSize_)
        return false;
    const std::uint64_t offset = block * blockSize_;
    if (offset > std::uint64_t(image_->capacity()) ||
        blockSize_ > std::uint64_t(image_->capacity()) - offset) return false;
    std::vector<std::uint8_t> data(blockSize_);
    if (!image_->readExactlyChecked(static_cast<std::int64_t>(offset), data.data(),
                                    static_cast<int>(data.size())) ||
        read32(data.data()) != kInodeMagic || (read32(data.data() + 24) & 0x10u) ||
        (read32(data.data() + 24) & 1u) == 0 || read32(data.data() + 64) != blockSize_) return false;
    Run self;
    if (!readRun(data.data() + 4, &self) || self.length != 1 ||
        (std::uint64_t(self.group) << allocationGroupShift_) + self.start != block) return false;
    Inode parsed;
    parsed.block = block;
    parsed.mode = read32(data.data() + 20);
    const std::uint32_t type = parsed.mode & 0170000u;
    const std::uint32_t flags = read32(data.data() + 24);
    if (type == 0120000u && (flags & 0x40u) == 0) {
        const std::uint8_t* target = data.data() + 72;
        const std::uint8_t* end = std::find(target, target + 144, 0);
        parsed.size = static_cast<std::uint64_t>(end - target);
        parsed.inlineSymlink = true;
        parsed.inlineData.assign(target, end);
    } else {
        parsed.size = read64(data.data() + 208);
        if (!streamRuns(data.data(), parsed.size, &parsed.runs)) return false;
    }
    *inode = std::move(parsed);
    return true;
}

bool BeFsReader::streamRuns(const std::uint8_t* inodeData, std::uint64_t size,
                            std::vector<Run>* runs) const
{
    if (!inodeData || !runs) return false;
    runs->clear();
    std::uint64_t available = 0;
    for (std::size_t i = 0; i < 12; ++i) {
        Run run;
        if (!readRun(inodeData + 72 + i * 8, &run)) return false;
        if (!run.length) break;
        available += std::uint64_t(run.length) * blockSize_;
        runs->push_back(run);
    }
    const std::uint64_t maxDirect = read64(inodeData + 168);
    const std::uint64_t maxIndirect = read64(inodeData + 184);
    const std::uint64_t maxDouble = read64(inodeData + 200);
    if (maxDirect && maxDirect != available) return false;

    Run indirect;
    if (!readRun(inodeData + 176, &indirect)) return false;
    if (indirect.length) {
        std::uint64_t physical = 0;
        if (!runOffset(indirect, &physical)) return false;
        std::size_t pointersRead = 0;
        bool done = false;
        std::vector<std::uint8_t> table(blockSize_);
        for (std::uint32_t block = 0; block < indirect.length && !done; ++block) {
            if (++pointersRead > kMaxRunPointers ||
                !image_->readExactlyChecked(static_cast<std::int64_t>(physical) +
                                                std::int64_t(block) * blockSize_,
                                            table.data(), static_cast<int>(table.size())))
                return false;
            for (std::size_t at = 0; at + 8 <= table.size(); at += 8) {
                Run run;
                if (!readRun(table.data() + at, &run)) return false;
                if (!run.length) { done = true; break; }
                if (runs->size() >= kMaxRunPointers) return false;
                available += std::uint64_t(run.length) * blockSize_;
                runs->push_back(run);
            }
        }
    }
    if (maxIndirect && maxIndirect != available) return false;

    Run doubleIndirect;
    if (!readRun(inodeData + 192, &doubleIndirect)) return false;
    if (doubleIndirect.length) {
        std::uint64_t outerOffset = 0;
        if (!runOffset(doubleIndirect, &outerOffset)) return false;
        bool done = false;
        std::size_t pointersRead = 0;
        std::vector<std::uint8_t> outer(blockSize_);
        std::vector<std::uint8_t> second(blockSize_);
        for (std::uint32_t outerBlock = 0; outerBlock < doubleIndirect.length && !done; ++outerBlock) {
            if (++pointersRead > kMaxRunPointers ||
                !image_->readExactlyChecked(static_cast<std::int64_t>(outerOffset) +
                                                std::int64_t(outerBlock) * blockSize_,
                                            outer.data(), static_cast<int>(outer.size())))
                return false;
            for (std::size_t at = 0; at + 8 <= outer.size() && !done; at += 8) {
                Run secondLevel;
                if (!readRun(outer.data() + at, &secondLevel)) return false;
                if (!secondLevel.length) { done = true; break; }
                std::uint64_t secondOffset = 0;
                if (!runOffset(secondLevel, &secondOffset)) return false;
                for (std::uint32_t secondBlock = 0; secondBlock < secondLevel.length && !done;
                     ++secondBlock) {
                    if (++pointersRead > kMaxRunPointers ||
                        !image_->readExactlyChecked(static_cast<std::int64_t>(secondOffset) +
                                                        std::int64_t(secondBlock) * blockSize_,
                                                    second.data(), static_cast<int>(second.size())))
                        return false;
                    for (std::size_t inner = 0; inner + 8 <= second.size(); inner += 8) {
                        Run run;
                        if (!readRun(second.data() + inner, &run)) return false;
                        if (!run.length) { done = true; break; }
                        if (runs->size() >= kMaxRunPointers) return false;
                        available += std::uint64_t(run.length) * blockSize_;
                        runs->push_back(run);
                    }
                }
            }
        }
    }
    if (maxDouble && maxDouble != available) return false;
    return size <= available;
}

bool BeFsReader::readStream(const Inode& inode, std::uint64_t offset, std::uint8_t* data,
                            std::size_t length) const
{
    if ((!data && length) || offset > inode.size || length > inode.size - offset) return false;
    std::uint64_t logical = 0;
    std::size_t copied = 0;
    for (const Run& run : inode.runs) {
        std::uint64_t physical = 0;
        if (!runOffset(run, &physical)) return false;
        const std::uint64_t span = std::uint64_t(run.length) * blockSize_;
        const std::uint64_t end = logical + span;
        if (offset < end && offset + length > logical) {
            const std::uint64_t first = std::max(offset, logical);
            const std::uint64_t last = std::min(offset + length, end);
            const std::size_t amount = static_cast<std::size_t>(last - first);
            const std::uint64_t source = physical + first - logical;
            if (!image_->readExactlyChecked(static_cast<std::int64_t>(source), data + copied,
                                            static_cast<int>(amount))) return false;
            copied += amount;
        }
        logical = end;
        if (copied == length) return true;
    }
    return copied == length;
}

bool BeFsReader::directory(const Inode& inode, std::vector<DiscEntry>* entries,
                           std::map<std::string, std::uint64_t>* children) const
{
    if (!entries || !children || (inode.mode & 0170000u) != 0040000u || inode.size < 40)
        return false;
    std::uint8_t header[40];
    if (!readStream(inode, 0, header, sizeof(header)) || read32(header) != kTreeMagic) return false;
    const std::uint32_t nodeSize = read32(header + 4);
    const std::uint32_t maxLevels = read32(header + 8);
    const std::uint32_t dataType = read32(header + 12);
    const std::uint64_t root = read64(header + 16);
    if (nodeSize < 512 || nodeSize > 8192 || (nodeSize & (nodeSize - 1)) ||
        maxLevels == 0 || maxLevels > 64 || dataType != 0 || root == kTreeNull ||
        root % nodeSize || root > inode.size || nodeSize > inode.size - root) return false;

    std::set<std::uint64_t> visited;
    std::vector<std::uint64_t> pending(1, root);
    std::size_t visitedCount = 0;
    while (!pending.empty()) {
        const std::uint64_t nodeOffset = pending.back();
        pending.pop_back();
        if (!visited.insert(nodeOffset).second || ++visitedCount > kMaxTreeNodes ||
            nodeOffset % nodeSize || nodeOffset > inode.size || nodeSize > inode.size - nodeOffset)
            return false;
        std::vector<std::uint8_t> node(nodeSize);
        if (!readStream(inode, nodeOffset, node.data(), node.size())) return false;
        const std::uint64_t overflow = read64(node.data() + 16);
        const std::uint16_t count = read16(node.data() + 24);
        const std::uint16_t keyBytes = read16(node.data() + 26);
        const std::uint64_t lengthsAt = aligned8(28u + keyBytes);
        const std::uint64_t valuesAt = lengthsAt + std::uint64_t(count) * 2;
        if (keyBytes > nodeSize - 28 || lengthsAt > nodeSize ||
            valuesAt > nodeSize || std::uint64_t(count) * 8 > nodeSize - valuesAt)
            return false;
        std::uint16_t priorLength = 0;
        for (std::uint16_t i = 0; i < count; ++i) {
            const std::uint16_t cumulative = read16(node.data() + lengthsAt + i * 2);
            if (cumulative < priorLength || cumulative > keyBytes ||
                cumulative - priorLength > 255) return false;
            const std::uint16_t keyLength = cumulative - priorLength;
            const std::string key(reinterpret_cast<const char*>(node.data() + 28 + priorLength),
                                  keyLength);
            const std::uint64_t value = read64(node.data() + valuesAt + std::uint64_t(i) * 8);
            if (overflow == kTreeNull) {
                if (key == "." || key == "..") {
                    priorLength = cumulative;
                    continue;
                }
                if (key.empty() || key.find('/') != std::string::npos || children->count(key) ||
                    value >= blockCount_) return false;
                Inode child;
                if (!readInode(value, &child)) return false;
                const bool isDirectory = (child.mode & 0170000u) == 0040000u;
                if (!isDirectory && (child.mode & 0170000u) != 0100000u &&
                    (child.mode & 0170000u) != 0120000u) return false;
                (*children)[key] = value;
                entries->push_back(DiscEntry(key, isDirectory,
                    isDirectory ? 0 : static_cast<std::int64_t>(child.size)));
            } else {
                if (value == kTreeNull || value % nodeSize || value > inode.size ||
                    nodeSize > inode.size - value) return false;
                pending.push_back(value);
            }
            priorLength = cumulative;
        }
        if (overflow != kTreeNull) {
            if (overflow % nodeSize || overflow > inode.size ||
                nodeSize > inode.size - overflow) return false;
            pending.push_back(overflow);
        }
    }
    return true;
}

bool BeFsReader::findDirectory(const std::string& path, Inode* inode) const
{
    if (!valid_ || !inode) return false;
    Inode current;
    if (!readInode(rootBlock_, &current)) return false;
    const std::vector<std::string> parts = components(path);
    if (path.size() && parts.empty()) return false;
    for (const std::string& part : parts) {
        std::vector<DiscEntry> entries;
        std::map<std::string, std::uint64_t> children;
        if (!directory(current, &entries, &children)) return false;
        const auto found = children.find(part);
        if (found == children.end() || !readInode(found->second, &current) ||
            (current.mode & 0170000u) != 0040000u) return false;
    }
    *inode = std::move(current);
    return true;
}

bool BeFsReader::findFile(const std::string& path, Inode* inode) const
{
    const std::vector<std::string> parts = components(path);
    if (parts.empty() || !inode) return false;
    std::string parent;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        if (!parent.empty()) parent += '/';
        parent += parts[i];
    }
    Inode dir;
    if (!findDirectory(parent, &dir)) return false;
    std::vector<DiscEntry> entries;
    std::map<std::string, std::uint64_t> children;
    if (!directory(dir, &entries, &children)) return false;
    const auto found = children.find(parts.back());
    return found != children.end() && readInode(found->second, inode) &&
           (inode->mode & 0170000u) != 0040000u;
}

std::vector<DiscEntry> BeFsReader::list(const std::string& path) const
{
    Inode inode;
    if (!findDirectory(path, &inode)) return {};
    std::vector<DiscEntry> entries;
    std::map<std::string, std::uint64_t> children;
    return directory(inode, &entries, &children) ? entries : std::vector<DiscEntry>();
}

ByteStorePtr BeFsReader::openFile(const std::string& path) const
{
    Inode inode;
    if (!findFile(path, &inode) || inode.size > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
        return {};
    if (inode.inlineSymlink) return std::make_shared<MemoryStore>(inode.inlineData);
    class BeFsFileStore final : public IByteStore {
    public:
        BeFsFileStore(ByteStorePtr image, std::uint32_t blockSize, std::uint32_t agShift,
                      std::vector<Run> runs, std::uint64_t size)
            : image_(std::move(image)), blockSize_(blockSize), agShift_(agShift),
              runs_(std::move(runs)), size_(size) {}
        std::int64_t capacity() const override { return static_cast<std::int64_t>(size_); }
        int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
            if (!image_ || !dst || pos < 0 || count <= 0 || std::uint64_t(pos) >= size_) return 0;
            const std::uint64_t wanted = std::min<std::uint64_t>(count, size_ - pos);
            std::uint64_t logical = 0;
            std::uint64_t copied = 0;
            for (const Run& run : runs_) {
                const std::uint64_t block = (std::uint64_t(run.group) << agShift_) + run.start;
                const std::uint64_t physical = block * blockSize_;
                const std::uint64_t span = std::uint64_t(run.length) * blockSize_;
                const std::uint64_t end = logical + span;
                if (std::uint64_t(pos) < end && std::uint64_t(pos) + wanted > logical) {
                    const std::uint64_t first = std::max<std::uint64_t>(pos, logical);
                    const std::uint64_t last = std::min<std::uint64_t>(std::uint64_t(pos) + wanted, end);
                    const int amount = static_cast<int>(last - first);
                    const int got = image_->read(static_cast<std::int64_t>(physical + first - logical),
                                                 dst + copied, amount);
                    if (got != amount) return static_cast<int>(copied + std::max(got, 0));
                    copied += static_cast<std::uint64_t>(got);
                }
                logical = end;
                if (copied == wanted) break;
            }
            return static_cast<int>(copied);
        }
    private:
        ByteStorePtr image_;
        std::uint32_t blockSize_;
        std::uint32_t agShift_ = 0;
        std::vector<Run> runs_;
        std::uint64_t size_;
    };
    std::shared_ptr<BeFsFileStore> result = std::make_shared<BeFsFileStore>(
        image_, blockSize_, allocationGroupShift_, inode.runs, inode.size);
    return result;
}

}  // namespace fs
}  // namespace peare

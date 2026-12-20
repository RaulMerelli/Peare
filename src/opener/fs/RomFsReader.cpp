#include "RomFsReader.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <set>

namespace peare {
namespace fs {
namespace {

const std::uint8_t kMagic[] = {'-', 'r', 'o', 'm', '1', 'f', 's', '-'};
const std::uint64_t kAlignment = 16;
const unsigned kTypeMask = 7;
const unsigned kHardLink = 0;
const unsigned kDirectory = 1;
const unsigned kRegular = 2;
const unsigned kSymlink = 3;
const unsigned kBlockDevice = 4;
const unsigned kCharacterDevice = 5;
const unsigned kSocket = 6;
const unsigned kFifo = 7;
const std::uint32_t kOffsetMask = ~std::uint32_t(15);
const std::uint32_t kMaximumNameLength = 128;

std::uint64_t align16(std::uint64_t value) {
    return (value + 15) & ~std::uint64_t(15);
}

bool superblock(const std::uint8_t* data, std::size_t size,
                std::uint32_t* imageSize, std::uint64_t* rootOffset,
                std::string* volumeName) {
    if (!data || size < 32 || std::memcmp(data, kMagic, sizeof(kMagic)) != 0)
        return false;

    const std::uint32_t declaredSize =
        (std::uint32_t(data[8]) << 24) | (std::uint32_t(data[9]) << 16) |
        (std::uint32_t(data[10]) << 8) | data[11];
    if (declaredSize < 32) return false;

    const std::size_t nameLimit = static_cast<std::size_t>(
        std::min<std::uint64_t>(kMaximumNameLength, declaredSize - 16));
    const std::size_t available = std::min(size - 16, nameLimit);
    const std::uint8_t* end = static_cast<const std::uint8_t*>(
        std::memchr(data + 16, 0, available));
    if (!end) return false;

    const std::size_t nameLength = static_cast<std::size_t>(end - (data + 16));
    const std::uint64_t root = align16(16 + nameLength + 1);
    if (root > declaredSize || declaredSize - root < 16 || root + 16 > size)
        return false;

    const std::size_t checksumLength = static_cast<std::size_t>(
        std::min<std::uint32_t>(declaredSize, 512));
    if (size >= checksumLength) {
        std::uint32_t sum = 0;
        for (std::size_t i = 0; i + 4 <= checksumLength; i += 4) {
            sum += (std::uint32_t(data[i]) << 24) |
                   (std::uint32_t(data[i + 1]) << 16) |
                   (std::uint32_t(data[i + 2]) << 8) | data[i + 3];
        }
        if (sum != 0) return false;
    }

    if (imageSize) *imageSize = declaredSize;
    if (rootOffset) *rootOffset = root;
    if (volumeName)
        volumeName->assign(reinterpret_cast<const char*>(data + 16), nameLength);
    return true;
}

class RomFsFileStore final : public IByteStore {
public:
    RomFsFileStore(ByteStorePtr image, std::uint64_t offset, std::uint32_t size)
        : image_(std::move(image)), offset_(offset), size_(size) {}

    std::int64_t capacity() const override { return size_; }
    int read(std::int64_t position, std::uint8_t* destination, int count) const override {
        if (!image_ || !destination || count <= 0 || position < 0 ||
            static_cast<std::uint64_t>(position) >= size_) return 0;
        const int length = static_cast<int>(std::min<std::uint64_t>(
            static_cast<std::uint64_t>(count), size_ - static_cast<std::uint64_t>(position)));
        if (offset_ + static_cast<std::uint64_t>(position) >
            static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) return 0;
        return image_->read(static_cast<std::int64_t>(offset_ + position), destination, length);
    }

private:
    ByteStorePtr image_;
    std::uint64_t offset_;
    std::uint32_t size_;
};

}  // namespace

bool RomFsReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    return superblock(data, size, nullptr, nullptr, nullptr);
}

bool RomFsReader::hasHeader(const ByteStorePtr& image) {
    if (!image || image->capacity() < 512) return false;
    std::uint8_t header[512];
    if (!image->readExactlyChecked(0, header, sizeof(header))) return false;
    std::uint32_t declaredSize = 0;
    std::uint64_t rootOffset = 0;
    std::string name;
    if (!superblock(header, sizeof(header), &declaredSize, &rootOffset, &name) ||
        declaredSize > static_cast<std::uint64_t>(image->capacity())) return false;
    RomFsReader reader(image);
    return reader.valid();
}

RomFsReader::RomFsReader(ByteStorePtr image) : image_(std::move(image)) {
    std::uint8_t header[512];
    if (!image_ || image_->capacity() < static_cast<std::int64_t>(sizeof(header)) ||
        !image_->readExactlyChecked(0, header, sizeof(header)) ||
        !superblock(header, sizeof(header), &imageSize_, &rootOffset_, &volumeName_)) {
        error_ = "Invalid ROMFS superblock or checksum";
        return;
    }
    if (imageSize_ > static_cast<std::uint64_t>(image_->capacity())) {
        error_ = "ROMFS image is truncated";
        return;
    }

    Node root;
    if (!readNode(rootOffset_, &root) || root.type != kDirectory) {
        error_ = "Invalid ROMFS root directory";
        return;
    }
    valid_ = true;
}

std::string RomFsReader::friendlyName() const {
    return volumeName_.empty() ? "ROMFS" : "ROMFS (" + volumeName_ + ")";
}

std::uint32_t RomFsReader::read32(const std::uint8_t* data) const {
    return (std::uint32_t(data[0]) << 24) | (std::uint32_t(data[1]) << 16) |
           (std::uint32_t(data[2]) << 8) | data[3];
}

bool RomFsReader::readAt(std::uint64_t offset, std::uint8_t* destination, int count) const {
    return image_ && offset <= imageSize_ && count >= 0 &&
           static_cast<std::uint64_t>(count) <= imageSize_ - offset &&
           offset <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) &&
           image_->readExactlyChecked(static_cast<std::int64_t>(offset), destination, count);
}

bool RomFsReader::readNode(std::uint64_t offset, Node* node) const {
    if (!node || offset < rootOffset_ || (offset & 15) || offset > imageSize_ ||
        imageSize_ - offset < 17) return false;

    std::uint8_t header[16];
    if (!readAt(offset, header, sizeof(header))) return false;
    Node parsed;
    parsed.headerOffset = offset;
    parsed.next = read32(header);
    parsed.spec = read32(header + 4);
    parsed.size = read32(header + 8);
    parsed.type = parsed.next & kTypeMask;
    if (parsed.type > kFifo) return false;

    const std::uint64_t availableName = std::min<std::uint64_t>(
        kMaximumNameLength, imageSize_ - offset - sizeof(header));
    std::vector<std::uint8_t> nameBytes(static_cast<std::size_t>(availableName));
    if (nameBytes.empty() || !readAt(offset + sizeof(header), nameBytes.data(),
                                     static_cast<int>(nameBytes.size()))) return false;
    const std::vector<std::uint8_t>::const_iterator terminator =
        std::find(nameBytes.begin(), nameBytes.end(), std::uint8_t(0));
    if (terminator == nameBytes.end()) return false;
    parsed.name.assign(reinterpret_cast<const char*>(nameBytes.data()),
                       static_cast<std::size_t>(terminator - nameBytes.begin()));
    if (parsed.name.find('/') != std::string::npos) return false;

    const std::uint64_t nameLength = static_cast<std::uint64_t>(parsed.name.size()) + 1;
    if (offset > std::numeric_limits<std::uint64_t>::max() - 16 - nameLength) return false;
    parsed.dataOffset = align16(offset + 16 + nameLength);
    if (parsed.dataOffset > imageSize_) return false;

    if (parsed.type != kRegular && parsed.type != kSymlink && parsed.size != 0) return false;
    const std::size_t metadataLength = static_cast<std::size_t>(parsed.dataOffset - offset);
    std::vector<std::uint8_t> metadata(metadataLength);
    if (!readAt(offset, metadata.data(), static_cast<int>(metadata.size()))) return false;
    std::uint32_t checksum = 0;
    for (std::size_t i = 0; i + 4 <= metadata.size(); i += 4)
        checksum += read32(metadata.data() + i);
    if (checksum != 0) return false;

    const std::uint32_t nextOffset = parsed.next & kOffsetMask;
    if (nextOffset && (nextOffset < rootOffset_ || (nextOffset & 15) || nextOffset >= imageSize_))
        return false;
    if ((parsed.type == kRegular || parsed.type == kSymlink) &&
        parsed.size > imageSize_ - parsed.dataOffset) return false;
    if (parsed.type == kDirectory) {
        const std::uint32_t firstChild = parsed.spec & kOffsetMask;
        if (firstChild && (firstChild < rootOffset_ || (firstChild & 15) || firstChild >= imageSize_))
            return false;
    }
    if (parsed.type == kHardLink) {
        const std::uint32_t target = parsed.spec & kOffsetMask;
        if (!target || target < rootOffset_ || (target & 15) || target >= imageSize_) return false;
    }

    *node = std::move(parsed);
    return true;
}

bool RomFsReader::resolveLink(const Node& node, Node* target) const {
    if (!target) return false;
    Node current = node;
    std::set<std::uint64_t> seen;
    while (current.type == kHardLink) {
        if (!seen.insert(current.headerOffset).second) return false;
        const std::uint32_t targetOffset = current.spec & kOffsetMask;
        if (!readNode(targetOffset, &current)) return false;
    }
    *target = current;
    return true;
}

bool RomFsReader::children(const Node& directory, std::vector<Node>* nodes,
                           const std::string& find, Node* found) const {
    Node resolvedDirectory;
    if (directory.type != kDirectory || !resolveLink(directory, &resolvedDirectory) ||
        resolvedDirectory.type != kDirectory) return false;

    std::set<std::uint32_t> seen;
    std::uint32_t offset = resolvedDirectory.spec & kOffsetMask;
    while (offset) {
        if (!seen.insert(offset).second) return false;
        Node child;
        if (!readNode(offset, &child)) return false;
        Node effective;
        if (!resolveLink(child, &effective)) return false;
        if (child.name.empty()) return false;
        if (child.name != "." && child.name != "..") {
            if (found && child.name == find) {
                *found = effective;
                found->name = child.name;
                return true;
            }
            if (nodes) {
                child.type = effective.type;
                child.spec = effective.spec;
                child.size = effective.size;
                child.dataOffset = effective.dataOffset;
                nodes->push_back(std::move(child));
            }
        }
        offset = child.next & kOffsetMask;
    }
    return found == nullptr;
}

bool RomFsReader::resolve(const std::string& path, Node* node) const {
    if (!valid_ || !node || !readNode(rootOffset_, node)) return false;
    std::size_t start = 0;
    while (start < path.size()) {
        while (start < path.size() && path[start] == '/') ++start;
        if (start == path.size()) break;
        const std::size_t end = path.find('/', start);
        const std::string component = path.substr(start, end - start);
        if (component == "." || component == ".." || node->type != kDirectory) return false;
        Node child;
        if (!children(*node, nullptr, component, &child)) return false;
        *node = std::move(child);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

std::vector<DiscEntry> RomFsReader::list(const std::string& path) const {
    Node directory;
    std::vector<Node> entries;
    if (!resolve(path, &directory) || directory.type != kDirectory ||
        !children(directory, &entries, std::string(), nullptr)) return {};

    std::vector<DiscEntry> result;
    result.reserve(entries.size());
    for (const Node& entry : entries) {
        const bool isDirectory = entry.type == kDirectory;
        const std::int64_t length = entry.type == kRegular || entry.type == kSymlink
            ? entry.size : 0;
        DiscEntry item(entry.name, isDirectory, length);
        if (entry.type == kBlockDevice) item.type = "ROMFS_BLOCK_DEVICE";
        else if (entry.type == kCharacterDevice) item.type = "ROMFS_CHARACTER_DEVICE";
        else if (entry.type == kSocket) item.type = "ROMFS_SOCKET";
        else if (entry.type == kFifo) item.type = "ROMFS_FIFO";
        else if (entry.type != kDirectory && entry.type != kRegular && entry.type != kSymlink)
            return {};
        result.push_back(std::move(item));
    }
    return result;
}

ByteStorePtr RomFsReader::openFile(const std::string& path) const {
    Node node;
    if (!resolve(path, &node) || (node.type != kRegular && node.type != kSymlink)) return {};
    return std::make_shared<RomFsFileStore>(image_, node.dataOffset, node.size);
}

}  // namespace fs
}  // namespace peare

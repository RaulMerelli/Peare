#include "JffsReader.h"

#include <algorithm>
#include <limits>
#include <mutex>
#include <utility>

namespace peare {
namespace fs {
namespace {

const unsigned headerSize = 60;

std::uint16_t word(const std::uint8_t* p, bool big) {
    return big ? (std::uint16_t(p[0]) << 8) | p[1] : p[0] | (std::uint16_t(p[1]) << 8);
}

std::uint32_t dword(const std::uint8_t* p, bool big) {
    return big ? (std::uint32_t(word(p, true)) << 16) | word(p + 2, true)
               : word(p, false) | (std::uint32_t(word(p + 2, false)) << 16);
}

std::uint32_t sum(const std::uint8_t* p, std::size_t n) {
    std::uint32_t result = 0;
    while (n--) result += *p++;
    return result;
}

bool validHeader(const std::uint8_t* p, bool big) {
    if (dword(p, big) != 0x34383931) return false;
    // The accurate and checksum fields are excluded from the checksum.
    return std::uint16_t(sum(p, 51) + sum(p + 52, 6)) == word(p + 58, big);
}

std::uint64_t aligned(std::uint32_t size) {
    return (std::uint64_t(size) + 3) & ~std::uint64_t(3);
}

bool checkData(const ByteStorePtr& image, const JffsReader::Data& data) {
    std::uint8_t buffer[8192];
    std::uint32_t checksum = 0, pos = 0;
    while (pos < data.size) {
        const int n = static_cast<int>(std::min<std::uint32_t>(sizeof(buffer), data.size - pos));
        if (!image->readExactlyChecked(static_cast<std::int64_t>(data.physical + pos), buffer, n)) return false;
        checksum += sum(buffer, n);
        pos += n;
    }
    return checksum == data.checksum;
}

class JffsFileStore final : public IByteStore {
public:
    JffsFileStore(ByteStorePtr image, std::uint64_t size, std::vector<JffsReader::Extent> extents)
        : image_(std::move(image)), size_(size), extents_(std::move(extents)) {}

    std::int64_t capacity() const override { return static_cast<std::int64_t>(size_); }
    bool validate() const override {
        for (const auto& extent : extents_)
            if (!checkData(image_, extent.data)) return false;
        return true;
    }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || std::uint64_t(pos) >= size_) return 0;
        const int wanted = static_cast<int>(std::min<std::uint64_t>(count, size_ - pos));
        int done = 0;
        for (const auto& extent : extents_) {
            std::uint64_t at = std::uint64_t(pos) + done;
            if (at >= extent.offset + extent.size) continue;
            if (at < extent.offset) {
                const int gap = static_cast<int>(std::min<std::uint64_t>(extent.offset - at, wanted - done));
                std::fill_n(dst + done, gap, 0);
                done += gap;
                if (done == wanted) return done;
                at += gap;
            }
            const int n = static_cast<int>(std::min<std::uint64_t>(extent.offset + extent.size - at, wanted - done));
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!checked_ || checkedPhysical_ != extent.data.physical) {
                    if (!checkData(image_, extent.data)) return done;
                    checked_ = true;
                    checkedPhysical_ = extent.data.physical;
                }
            }
            const std::uint64_t physical = extent.data.physical + extent.start + at - extent.offset;
            if (!image_->readExactlyChecked(static_cast<std::int64_t>(physical), dst + done, n)) return done;
            done += n;
            if (done == wanted) return done;
        }
        std::fill_n(dst + done, wanted - done, 0);
        return wanted;
    }

private:
    ByteStorePtr image_;
    std::uint64_t size_;
    std::vector<JffsReader::Extent> extents_;
    mutable std::mutex mutex_;
    mutable bool checked_ = false;
    mutable std::uint64_t checkedPhysical_ = 0;
};

struct Node {
    std::uint32_t version = 0, parent = 0, mode = 0, offset = 0, removed = 0, target = 0;
    std::string name;
    JffsReader::Data data;
    bool deleted = false, rename = false;
};

// JFFS1 records insertions and removals, so later extents can move in the file.
bool applyData(std::uint64_t* size, std::vector<JffsReader::Extent>* extents, const Node& node) {
    if (!node.data.size && !node.removed) return true;
    const std::uint64_t at = node.offset;
    if (!node.removed && at >= *size) {
        *size = at + node.data.size;
        if (node.data.size) {
            JffsReader::Extent added;
            added.offset = at;
            added.size = node.data.size;
            added.data = node.data;
            extents->push_back(added);
        }
        return true;
    }
    const std::uint64_t end = at + node.removed;
    const std::uint64_t oldSize = std::max(*size, at);
    const std::uint64_t removed = std::min<std::uint64_t>(node.removed, oldSize - at);
    const std::uint64_t newSize = oldSize - removed + node.data.size;
    if (newSize > std::uint64_t(std::numeric_limits<std::int64_t>::max())) return false;
    std::vector<JffsReader::Extent> updated;
    for (const auto& old : *extents) {
        const std::uint64_t oldEnd = old.offset + old.size;
        if (old.offset < at) {
            JffsReader::Extent left = old;
            left.size = static_cast<std::uint32_t>(std::min(oldEnd, at) - old.offset);
            updated.push_back(left);
        }
        const std::uint64_t rightStart = std::max(old.offset, end);
        if (rightStart < oldEnd) {
            JffsReader::Extent right = old;
            right.start += static_cast<std::uint32_t>(rightStart - old.offset);
            right.size = static_cast<std::uint32_t>(oldEnd - rightStart);
            right.offset = rightStart - removed + node.data.size;
            updated.push_back(right);
        }
    }
    if (node.data.size) {
        JffsReader::Extent added;
        added.offset = at;
        added.size = node.data.size;
        added.data = node.data;
        updated.push_back(added);
    }
    std::sort(updated.begin(), updated.end(), [](const JffsReader::Extent& a, const JffsReader::Extent& b) {
        return a.offset < b.offset;
    });
    *size = newSize;
    extents->swap(updated);
    return true;
}

}  // namespace

bool JffsReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    return data && size >= headerSize && (validHeader(data, false) || validHeader(data, true)) &&
           (dword(data + 4, dword(data, true) == 0x34383931) != 0);
}

bool JffsReader::hasHeader(const ByteStorePtr& image) {
    if (!image || image->capacity() < headerSize) return false;
    std::uint8_t p[headerSize];
    if (!image->readExactlyChecked(0, p, headerSize)) return false;
    if (hasPrefix(p, headerSize)) return true;
    if (p[0] != 0xff || p[1] != 0xff || p[2] != 0xff || p[3] != 0xff) return false;
    const int count = static_cast<int>(std::min<std::int64_t>(image->capacity(), 65536));
    std::vector<std::uint8_t> prefix(count);
    if (!image->readExactlyChecked(0, prefix.data(), count)) return false;
    for (int pos = 4; pos <= count - int(headerSize); pos += 4)
        if (hasPrefix(prefix.data() + pos, count - pos)) return true;
    return false;
}

JffsReader::JffsReader(ByteStorePtr image) : image_(std::move(image)) {
    valid_ = scan();
    if (!valid_ && error_.empty()) error_ = "Invalid JFFS volume";
}

bool JffsReader::scan() {
    if (!hasHeader(image_)) return false;
    const std::int64_t length = image_->capacity();
    const int prefixSize = static_cast<int>(std::min<std::int64_t>(length, 65536));
    std::vector<std::uint8_t> prefix(prefixSize);
    if (!image_->readExactlyChecked(0, prefix.data(), prefixSize)) return false;
    int first = 0;
    while (first <= prefixSize - int(headerSize) && !hasPrefix(prefix.data() + first, prefixSize - first))
        first += 4;
    if (first > prefixSize - int(headerSize)) return false;
    const bool big = dword(prefix.data() + first, true) == 0x34383931;
    std::map<std::uint32_t, std::vector<Node>> versions;
    std::vector<std::uint32_t> replaced;
    std::vector<std::uint8_t> window(65536 + headerSize);
    std::int64_t windowStart = -1;
    int windowLength = 0;
    for (std::int64_t pos = first; pos <= length - headerSize;) {
        if (windowStart < 0 || pos < windowStart || pos + headerSize > windowStart + windowLength) {
            windowStart = pos - pos % 65536;
            windowLength = static_cast<int>(std::min<std::int64_t>(window.size(), length - windowStart));
            if (!image_->readExactlyChecked(windowStart, window.data(), windowLength)) return false;
        }
        const std::uint8_t* p = window.data() + (pos - windowStart);
        if (!validHeader(p, big)) {
            if (p[0] == 0xff && p[1] == 0xff && p[2] == 0xff && p[3] == 0xff) {
                const std::uint8_t* end = window.data() + windowLength;
                const auto next = std::find_if(p + 4, end, [](std::uint8_t byte) { return byte != 0xff; });
                pos = std::max(pos + 4, (windowStart + (next - window.data())) & ~std::int64_t(3));
                continue;
            }
            pos += 4;
            continue;
        }
        const std::uint32_t ino = dword(p + 4, big);
        const unsigned nameSize = p[48];
        const std::uint32_t dataSize = dword(p + 40, big);
        const std::uint64_t total = headerSize + aligned(nameSize) + aligned(dataSize);
        if (!ino || nameSize == 255 || total > std::uint64_t(length - pos)) return false;
        const std::uint8_t flags = p[50];
        // Cross-endian mkfs can retain the host's bitfield order.
        const bool rename = (flags & 0x42) != 0;
        const bool deleted = (flags & 0x81) != 0;
        if (p[51]) {
            Node node;
            node.version = dword(p + 12, big);
            node.parent = dword(p + 8, big);
            node.mode = dword(p + 16, big);
            node.offset = dword(p + 36, big);
            node.removed = dword(p + 44, big);
            node.deleted = deleted;
            node.rename = rename;
            node.data.physical = static_cast<std::uint64_t>(pos + headerSize + aligned(nameSize));
            node.data.size = dataSize;
            node.data.checksum = dword(p + 52, big);
            if (nameSize) {
                std::vector<std::uint8_t> name(nameSize);
                if (!image_->readExactlyChecked(pos + headerSize, name.data(), nameSize) ||
                    std::uint16_t(sum(name.data(), name.size())) != word(p + 56, big)) return false;
                node.name.assign(name.begin(), name.end());
                if (node.name == "." || node.name == ".." || node.name.find('/') != std::string::npos ||
                    node.name.find('\0') != std::string::npos) return false;
            }
            if (rename) {
                std::uint8_t target[4];
                if (dataSize != 4 || !image_->readExactlyChecked(static_cast<std::int64_t>(node.data.physical), target, 4) ||
                    !checkData(image_, node.data)) return false;
                node.target = dword(target, big);
                replaced.push_back(node.target);
                node.data.size = 0;
                node.removed = 0;
            }
            versions[ino].push_back(node);
        }
        pos += static_cast<std::int64_t>(total);
    }
    for (auto& pair : versions) {
        auto& nodes = pair.second;
        std::stable_sort(nodes.begin(), nodes.end(), [](const Node& a, const Node& b) {
            return a.version < b.version;
        });
        Inode& inode = inodes_[pair.first];
        for (const Node& node : nodes) {
            inode.parent = node.parent;
            inode.mode = node.mode;
            inode.deleted = inode.deleted || node.deleted;
            if (!node.name.empty()) inode.name = node.name;
            if (!node.rename && !applyData(&inode.size, &inode.extents, node)) return false;
        }
    }
    for (std::uint32_t ino : replaced) {
        const auto item = inodes_.find(ino);
        if (item != inodes_.end()) item->second.deleted = true;
    }
    const auto root = inodes_.find(1);
    if (root == inodes_.end() || (root->second.mode & 0170000) != 0040000 || root->second.deleted) return false;
    for (const auto& pair : inodes_) {
        const Inode& inode = pair.second;
        if (pair.first == 1 || inode.deleted || inode.name.empty()) continue;
        if (!children_[inode.parent].emplace(inode.name, pair.first).second) {
            error_ = "Duplicate JFFS directory name";
            return false;
        }
    }
    return true;
}

bool JffsReader::resolve(const std::string& path, std::uint32_t* ino) const {
    if (!valid_ || !ino) return false;
    *ino = 1;
    std::size_t pos = 0;
    while (pos < path.size()) {
        while (pos < path.size() && path[pos] == '/') ++pos;
        if (pos == path.size()) break;
        const std::size_t end = path.find('/', pos);
        const auto dir = children_.find(*ino);
        if (dir == children_.end()) return false;
        const auto entry = dir->second.find(path.substr(pos, end == std::string::npos ? end : end - pos));
        if (entry == dir->second.end()) return false;
        *ino = entry->second;
        pos = end == std::string::npos ? path.size() : end + 1;
    }
    return true;
}

std::vector<DiscEntry> JffsReader::list(const std::string& path) const {
    std::vector<DiscEntry> out;
    std::uint32_t ino = 0;
    if (!resolve(path, &ino)) return out;
    const auto dir = children_.find(ino);
    if (dir == children_.end()) return out;
    for (const auto& item : dir->second) {
        const Inode& inode = inodes_.at(item.second);
        const unsigned kind = inode.mode & 0170000;
        const bool directory = kind == 0040000;
        DiscEntry entry(item.first, directory, directory ? 0 : static_cast<std::int64_t>(inode.size));
        if (!directory && kind != 0100000 && kind != 0120000) entry.type = "JFFS_SPECIAL";
        out.push_back(entry);
    }
    return out;
}

ByteStorePtr JffsReader::openFile(const std::string& path) const {
    std::uint32_t ino = 0;
    if (!resolve(path, &ino)) return {};
    const Inode& inode = inodes_.at(ino);
    const unsigned kind = inode.mode & 0170000;
    if (kind != 0100000 && kind != 0120000) return {};
    return std::make_shared<JffsFileStore>(image_, inode.size, inode.extents);
}

}  // namespace fs
}  // namespace peare

#include "MinixReader.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <set>

namespace peare {
namespace fs {
namespace {

unsigned magicVersion(unsigned magic) {
    if (magic == 0x137f || magic == 0x138f) return 1;
    if (magic == 0x2468 || magic == 0x2478) return 2;
    return magic == 0x4d5a ? 3 : 0;
}

unsigned word(const std::uint8_t* p, bool big) {
    return big ? (unsigned(p[0]) << 8) | p[1] : p[0] | (unsigned(p[1]) << 8);
}

bool identify(const std::uint8_t* sb, unsigned* version, bool* big, unsigned* magic) {
    for (unsigned order = 0; order < 2; ++order) {
        const unsigned oldMagic = word(sb + 16, order != 0);
        const unsigned newMagic = word(sb + 24, order != 0);
        if (magicVersion(newMagic) == 3) {
            *version = 3;
            *magic = newMagic;
        } else if (magicVersion(oldMagic) == 1 || magicVersion(oldMagic) == 2) {
            *version = magicVersion(oldMagic);
            *magic = oldMagic;
        } else continue;
        *big = order != 0;
        const unsigned imap = word(sb + (*version == 3 ? 6 : 4), *big);
        const unsigned zmap = word(sb + (*version == 3 ? 8 : 6), *big);
        const unsigned block = *version == 3 ? word(sb + 28, *big) : 1024;
        if (!imap || !zmap || block < 1024 || block % 512 ||
            word(sb + (*version == 3 ? 12 : 10), *big) > 14) return false;
        return true;
    }
    return false;
}

class MinixFileStore final : public IByteStore {
public:
    MinixFileStore(std::int64_t size, std::function<int(std::uint64_t, std::uint8_t*, int)> read)
        : size_(size), read_(std::move(read)) {}
    std::int64_t capacity() const override { return size_; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (pos < 0 || pos >= size_ || !dst || count <= 0) return 0;
        return read_(std::uint64_t(pos), dst, static_cast<int>(std::min<std::int64_t>(count, size_ - pos)));
    }
private:
    std::int64_t size_;
    std::function<int(std::uint64_t, std::uint8_t*, int)> read_;
};

}  // namespace

bool MinixReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    unsigned version = 0, magic = 0;
    bool big = false;
    return data && size >= 1056 && identify(data + 1024, &version, &big, &magic);
}

bool MinixReader::hasHeader(const ByteStorePtr& image) {
    std::uint8_t sb[32];
    unsigned version = 0, magic = 0;
    bool big = false;
    return image && image->readExactlyChecked(1024, sb, sizeof(sb)) && identify(sb, &version, &big, &magic);
}

std::uint16_t MinixReader::u16(const std::uint8_t* p) const {
    return static_cast<std::uint16_t>(word(p, bigEndian_));
}

std::uint32_t MinixReader::u32(const std::uint8_t* p) const {
    return bigEndian_ ? (std::uint32_t(u16(p)) << 16) | u16(p + 2)
                      : u16(p) | (std::uint32_t(u16(p + 2)) << 16);
}

bool MinixReader::readAt(std::uint64_t pos, std::uint8_t* dst, int count) const {
    return image_ && pos <= std::uint64_t(std::numeric_limits<std::int64_t>::max()) &&
        image_->readExactlyChecked(static_cast<std::int64_t>(pos), dst, count);
}

MinixReader::MinixReader(ByteStorePtr image) : image_(std::move(image)) {
    std::uint8_t sb[32];
    unsigned magic = 0;
    if (!readAt(1024, sb, sizeof(sb)) || !identify(sb, &version_, &bigEndian_, &magic)) {
        error_ = "Invalid MINIX superblock";
        return;
    }
    const unsigned imap = u16(sb + (version_ == 3 ? 6 : 4));
    const unsigned zmap = u16(sb + (version_ == 3 ? 8 : 6));
    const unsigned shift = u16(sb + (version_ == 3 ? 12 : 10));
    inodeCount_ = version_ == 3 ? u32(sb) : u16(sb);
    zoneCount_ = version_ == 3 ? u32(sb + 20) : version_ == 2 ? u32(sb + 20) : u16(sb + 2);
    firstZone_ = u16(sb + (version_ == 3 ? 10 : 8));
    blockSize_ = version_ == 3 ? u16(sb + 28) : 1024;
    nameSize_ = version_ == 3 ? 60 : (magic == 0x138f || magic == 0x2478) ? 30 : 14;
    if (!inodeCount_ || !imap || !zmap || !zoneCount_ || shift > 14 ||
        blockSize_ < 1024 || blockSize_ % 512 ||
        (version_ == 3 && ((u16(sb + 14) & 0xff00) || sb[30]))) {
        error_ = "Invalid MINIX geometry";
        return;
    }
    zoneSize_ = std::uint64_t(blockSize_) << shift;
    inodeStart_ = (std::uint64_t(2) + imap + zmap) * blockSize_;
    const std::uint64_t inodeEnd = inodeStart_ + std::uint64_t(inodeCount_) * (version_ == 1 ? 32 : 64);
    const std::uint64_t minimumZone = (inodeEnd + zoneSize_ - 1) / zoneSize_;
    if (!firstZone_ && version_ == 3 && minimumZone <= std::numeric_limits<std::uint32_t>::max())
        firstZone_ = static_cast<std::uint32_t>(minimumZone);
    if (!firstZone_ || firstZone_ < minimumZone || firstZone_ >= zoneCount_ ||
        !image_ || image_->capacity() < 0 || inodeEnd > std::uint64_t(image_->capacity())) {
        error_ = "Invalid MINIX metadata bounds";
        return;
    }
    if (std::uint64_t(imap) * blockSize_ * 8 < std::uint64_t(inodeCount_) + 1 ||
        std::uint64_t(zmap) * blockSize_ * 8 < std::uint64_t(zoneCount_) - firstZone_ + 1) {
        error_ = "Invalid MINIX bitmap sizes";
        return;
    }
    Inode root;
    if (!inode(1, &root) || (root.mode & 0170000) != 0040000) {
        error_ = "Invalid MINIX root inode";
        return;
    }
    valid_ = true;
}

std::string MinixReader::friendlyName() const {
    return version_ == 1 ? "MINIX V1" : version_ == 2 ? "MINIX V2" : "MINIX V3";
}

bool MinixReader::inode(std::uint32_t number, Inode* out) const {
    if (!number || number > inodeCount_ || !out) return false;
    std::uint8_t bytes[64];
    const unsigned size = version_ == 1 ? 32 : 64;
    if (!readAt(inodeStart_ + std::uint64_t(number - 1) * size, bytes, size)) return false;
    out->mode = u16(bytes);
    out->size = u32(bytes + (version_ == 1 ? 4 : 8));
    const unsigned zones = version_ == 1 ? 9 : 10;
    for (unsigned i = 0; i < zones; ++i)
        out->zones[i] = version_ == 1 ? u16(bytes + 14 + i * 2) : u32(bytes + 24 + i * 4);
    return (out->mode & 0170000) != 0;
}

bool MinixReader::zoneAt(const Inode& node, std::uint64_t index, std::uint32_t* zone) const {
    const unsigned width = version_ == 1 ? 2 : 4;
    const std::uint64_t entries = blockSize_ / width;
    if (index < 7) *zone = node.zones[index];
    else {
        index -= 7;
        unsigned depth = 1;
        std::uint64_t span = entries;
        const unsigned maxDepth = version_ == 1 ? 2 : 3;
        while (index >= span && depth < maxDepth) {
            index -= span;
            span *= entries;
            ++depth;
        }
        if (index >= span) return false;
        std::uint32_t current = node.zones[6 + depth];
        for (unsigned level = depth; level; --level) {
            if (!current) { *zone = 0; return true; }
            if (current < firstZone_ || current >= zoneCount_) return false;
            span /= entries;
            const std::uint64_t slot = index / span;
            index %= span;
            std::uint8_t bytes[4];
            if (!readAt(std::uint64_t(current) * zoneSize_ + slot * width, bytes, width)) return false;
            current = width == 2 ? u16(bytes) : u32(bytes);
        }
        *zone = current;
    }
    return !*zone || (*zone >= firstZone_ && *zone < zoneCount_);
}

int MinixReader::readNode(const Inode& node, std::uint64_t pos, std::uint8_t* dst, int count) const {
    if (!dst || count <= 0 || pos >= node.size) return 0;
    const unsigned want = static_cast<unsigned>(std::min<std::uint64_t>(count, node.size - pos));
    unsigned done = 0;
    while (done < want) {
        const std::uint64_t at = pos + done;
        const std::uint64_t offset = at % zoneSize_;
        const int length = static_cast<int>(std::min<std::uint64_t>(want - done, zoneSize_ - offset));
        std::uint32_t zone = 0;
        if (!zoneAt(node, at / zoneSize_, &zone)) break;
        if (!zone) std::memset(dst + done, 0, length);
        else if (!readAt(std::uint64_t(zone) * zoneSize_ + offset, dst + done, length)) break;
        done += length;
    }
    return static_cast<int>(done);
}

bool MinixReader::entries(const Inode& dir, std::vector<DiscEntry>* out,
                          const std::string& find, std::uint32_t* number) const {
    const unsigned width = version_ == 3 ? 4 : 2;
    const unsigned record = width + nameSize_;
    if ((dir.mode & 0170000) != 0040000 || dir.size % record) return false;
    std::set<std::string> seen;
    std::vector<std::uint8_t> block(blockSize_);
    for (std::uint64_t base = 0; base < dir.size; base += blockSize_) {
        const unsigned length = static_cast<unsigned>(std::min<std::uint64_t>(blockSize_, dir.size - base));
        if (readNode(dir, base, block.data(), length) != static_cast<int>(length)) return false;
        for (unsigned pos = 0; pos < length; pos += record) {
            const std::uint8_t* bytes = block.data() + pos;
            const std::uint32_t child = width == 2 ? u16(bytes) : u32(bytes);
            if (!child) continue;
            unsigned n = 0;
            while (n < nameSize_ && bytes[width + n]) ++n;
            const std::string name(reinterpret_cast<const char*>(bytes + width), n);
            if (name == "." || name == "..") continue;
            if (name.empty() || name.find('/') != std::string::npos || !seen.insert(name).second) return false;
            if (number && name == find) { *number = child; return true; }
            if (out) {
                Inode node;
                if (!inode(child, &node)) return false;
                const unsigned kind = node.mode & 0170000;
                DiscEntry entry(name, kind == 0040000, kind == 0040000 ? 0 : node.size);
                if (kind != 0040000 && kind != 0100000 && kind != 0120000) entry.type = "MINIX_SPECIAL";
                out->push_back(entry);
            }
        }
    }
    return number == nullptr;
}

bool MinixReader::resolve(const std::string& path, Inode* out) const {
    if (!valid_ || !inode(1, out)) return false;
    std::size_t start = 0;
    while (start < path.size()) {
        while (start < path.size() && path[start] == '/') ++start;
        if (start == path.size()) break;
        const std::size_t end = path.find('/', start);
        const std::string name = path.substr(start, end - start);
        std::uint32_t child = 0;
        if (name == "." || name == ".." || !entries(*out, nullptr, name, &child) || !inode(child, out)) return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

std::vector<DiscEntry> MinixReader::list(const std::string& path) const {
    Inode node;
    std::vector<DiscEntry> result;
    if (!resolve(path, &node) || !entries(node, &result, "", nullptr)) result.clear();
    return result;
}

ByteStorePtr MinixReader::openFile(const std::string& path) const {
    Inode node;
    if (!resolve(path, &node)) return {};
    const unsigned kind = node.mode & 0170000;
    if (kind != 0100000 && kind != 0120000) return {};
    const MinixReader reader(*this);
    return std::make_shared<MinixFileStore>(node.size, [reader, node](std::uint64_t pos, std::uint8_t* dst, int count) {
        return reader.readNode(node, pos, dst, count);
    });
}

}  // namespace fs
}  // namespace peare

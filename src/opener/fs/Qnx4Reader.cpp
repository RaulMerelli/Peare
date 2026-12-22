#include "Qnx4Reader.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace peare {
namespace fs {
namespace {

const std::uint32_t kBlock = 512;
const std::uint32_t kRecord = 64;
const std::uint16_t kKindMask = 0170000;
const std::uint16_t kDirectory = 0040000;
const std::uint16_t kRegular = 0100000;
const std::uint16_t kSymlink = 0120000;
const std::uint16_t kFifo = 0010000;
const std::uint8_t kUsed = 1;
const std::uint8_t kLink = 8;

std::uint16_t le16(const std::uint8_t* p) {
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::string fieldName(const std::uint8_t* p, std::size_t limit) {
    std::size_t n = 0;
    while (n < limit && p[n]) ++n;
    return std::string(reinterpret_cast<const char*>(p), n);
}

bool rootRecord(const std::uint8_t* p) {
    return p[0] == '/' && !p[1] && (p[63] == kUsed || p[63] == (kUsed | 0x20)) &&
           (le16(p + 50) & kKindMask) == kDirectory && le32(p + 16) &&
           le32(p + 16) % kBlock == 0 && le32(p + 20) && le32(p + 24) && le16(p + 48);
}

bool containsBlock(std::uint32_t first, std::uint32_t count, std::uint32_t block) {
    return block >= first && std::uint64_t(block) < std::uint64_t(first) + count;
}

}  // namespace

bool Qnx4Reader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    if (!data || size < 2 * kBlock || !rootRecord(data + kBlock)) return false;
    const std::uint8_t* table = data + kBlock + kRecord;
    return (table[63] & (kUsed | kLink)) == kUsed &&
           (le16(table + 50) & kKindMask) == kRegular && le32(table + 16) &&
           le32(table + 20) && le32(table + 24);
}

bool Qnx4Reader::hasHeader(const ByteStorePtr& image) {
    std::uint8_t header[2 * kBlock];
    if (!image || !image->readExactlyChecked(0, header, sizeof(header)) ||
        !hasPrefix(header, sizeof(header))) return false;
    Qnx4Reader reader(image);
    return reader.valid();
}

Qnx4Reader::Qnx4Reader(ByteStorePtr image) : image_(std::move(image)) {
    std::uint8_t block[kBlock];
    if (!image_ || !image_->readExactlyChecked(kBlock, block, sizeof(block)) ||
        !rootRecord(block) || !parseInode(block, &root_)) {
        error_ = "Invalid QNX 4 root record";
        return;
    }
    Inode table;
    if (!parseInode(block + kRecord, &table) || (table.mode & kKindMask) != kRegular ||
        !extents(table, &inodeTable_) || table.size < kRecord) {
        error_ = "Invalid QNX 4 inode table";
        return;
    }
    std::vector<Extent> rootExtents;
    if (!extents(root_, &rootExtents) || rootExtents.empty()) {
        error_ = "Invalid QNX 4 root extents";
        return;
    }
    std::uint8_t dot[kRecord];
    if (!image_->readExactlyChecked(std::int64_t(root_.first - 1) * kBlock, dot, sizeof(dot)) ||
        dot[0] != '.' || dot[1] || dot[2] != 'I' || dot[3] != 3 ||
        std::memcmp(dot + 4, "QNX", 3) || !(dot[63] & kLink) ||
        le32(dot + 48) != 2 || dot[52] != 0) {
        error_ = "Invalid QNX 4 directory signature";
        return;
    }
    label_ = fieldName(block + 0x1c0, 48);
    valid_ = true;
}

std::string Qnx4Reader::friendlyName() const {
    return label_.empty() ? "QNX 4" : "QNX 4 (" + label_ + ")";
}

bool Qnx4Reader::parseInode(const std::uint8_t* p, Inode* inode) const {
    if (!(p[63] & kUsed) || (p[63] & kLink)) return false;
    Inode parsed;
    parsed.size = le32(p + 16);
    parsed.first = le32(p + 20);
    parsed.count = le32(p + 24);
    parsed.overflow = le32(p + 28);
    parsed.extents = le16(p + 48);
    parsed.mode = le16(p + 50);
    const std::uint16_t kind = parsed.mode & kKindMask;
    if (kind != kDirectory && kind != kRegular && kind != kSymlink && kind != kFifo)
        return false;
    if ((kind == kDirectory && (!parsed.size || parsed.size % kBlock)) ||
        (!parsed.extents && (parsed.first || parsed.count || parsed.overflow || parsed.size)) ||
        (parsed.extents && (!parsed.first || !parsed.count)) ||
        ((parsed.extents > 1) != (parsed.overflow != 0))) return false;
    *inode = parsed;
    return true;
}

bool Qnx4Reader::extents(const Inode& inode, std::vector<Extent>* result) const {
    result->clear();
    const std::uint64_t blocks = static_cast<std::uint64_t>(image_->capacity()) / kBlock;
    const auto add = [&](std::uint32_t first, std::uint32_t count) {
        if (!first || !count || std::uint64_t(first) + count - 1 > blocks ||
            std::uint64_t(first) + count - 1 > UINT32_MAX) return false;
        result->push_back(Extent{first, count});
        return true;
    };
    if (!inode.extents) return true;
    if (!add(inode.first, inode.count)) return false;
    std::uint32_t next = inode.overflow, previous = 0;
    std::set<std::uint32_t> seen;
    while (result->size() < inode.extents) {
        if (!next || next > blocks || !seen.insert(next).second) return false;
        std::uint8_t data[kBlock];
        if (!image_->readExactlyChecked(std::int64_t(next - 1) * kBlock, data, sizeof(data)) ||
            std::memcmp(data + 0x1f0, "IamXblk", 8) || le32(data + 4) != previous ||
            !data[8] || data[8] > 60 || data[8] > inode.extents - result->size()) return false;
        const unsigned used = data[8];
        for (unsigned i = 0; i < used; ++i)
            if (!add(le32(data + 16 + 8 * i), le32(data + 20 + 8 * i))) return false;
        previous = next;
        next = le32(data);
    }
    if (next) return false;
    std::uint64_t bytes = 0;
    for (const Extent& extent : *result) bytes += std::uint64_t(extent.count) * kBlock;
    return bytes >= inode.size;
}

ByteStorePtr Qnx4Reader::content(const Inode& inode) const {
    std::vector<Extent> ranges;
    if (!extents(inode, &ranges)) return {};
    if (!inode.size) return std::make_shared<ZeroStore>(0);
    std::vector<ByteStorePtr> parts;
    std::uint64_t remaining = inode.size;
    for (const Extent& range : ranges) {
        const std::uint64_t length = std::min(remaining, std::uint64_t(range.count) * kBlock);
        parts.push_back(std::make_shared<SubStore>(image_, std::int64_t(range.block - 1) * kBlock,
                                                   static_cast<std::int64_t>(length)));
        remaining -= length;
        if (!remaining) break;
    }
    return std::make_shared<ConcatStore>(std::move(parts));
}

bool Qnx4Reader::loadLongNames() const {
    std::call_once(longNamesOnce_, [&]() {
        const ByteStorePtr rootData = content(root_);
        if (!rootData) return;
        std::uint8_t block[kBlock];
        for (std::int64_t pos = 0; pos < rootData->capacity(); pos += kBlock) {
            if (!rootData->readExactlyChecked(pos, block, sizeof(block))) return;
            for (std::size_t offset = 0; offset < kBlock; offset += kRecord) {
                const std::uint8_t* record = block + offset;
                const std::uint8_t status = record[63] & (kUsed | kLink);
                if (!status || fieldName(record, status == kLink ? 48 : 16) != ".longfilenames")
                    continue;
                Inode names;
                if (status == kLink ? !linkedInode(le32(record + 48), record[52], &names)
                                    : status != kUsed || !parseInode(record, &names)) return;
                longNamesValid_ = (names.mode & kKindMask) == kRegular && extents(names, &longNames_);
                return;
            }
        }
    });
    return longNamesValid_;
}

bool Qnx4Reader::linkedInode(std::uint32_t block, std::uint8_t slot, Inode* inode) const {
    if (!block || slot >= 8) return false;
    if (block == 2 && slot >= 1 && slot <= 4) {
        std::uint8_t data[kRecord];
        return image_->readExactlyChecked(kBlock + slot * kRecord, data, sizeof(data)) &&
               parseInode(data, inode);
    }
    bool inTable = false;
    for (const Extent& range : inodeTable_)
        if (containsBlock(range.block, range.count, block)) inTable = true;
    if (!inTable) return false;
    std::uint8_t data[kRecord];
    return image_->readExactlyChecked(std::int64_t(block - 1) * kBlock + slot * kRecord,
                                      data, sizeof(data)) &&
           (data[63] & 0x10) && parseInode(data, inode);
}

bool Qnx4Reader::readDirectory(const Inode& inode, std::vector<Item>* items) const {
    items->clear();
    if ((inode.mode & kKindMask) != kDirectory) return false;
    ByteStorePtr data = content(inode);
    std::vector<Extent> ranges;
    if (!data || !extents(inode, &ranges)) return false;
    std::set<std::string> names;
    std::uint64_t rangeStart = 0;
    std::size_t rangeIndex = 0;
    std::uint8_t blockData[kBlock];
    for (std::uint64_t pos = 0; pos < inode.size; pos += kRecord) {
        while (rangeIndex < ranges.size() &&
               pos >= rangeStart + std::uint64_t(ranges[rangeIndex].count) * kBlock) {
            rangeStart += std::uint64_t(ranges[rangeIndex++].count) * kBlock;
        }
        if (rangeIndex == ranges.size()) return false;
        if (pos % kBlock == 0 &&
            !data->readExactlyChecked(static_cast<std::int64_t>(pos), blockData, sizeof(blockData)))
            return false;
        const std::uint8_t* record = blockData + pos % kBlock;
        const std::uint8_t status = record[63];
        if (!(status & (kUsed | kLink))) continue;
        if ((status & (kUsed | kLink)) == (kUsed | kLink)) return false;
        const bool link = (status & kLink) != 0;
        std::string name = fieldName(record, link ? 48 : 16);
        if (name == "." || name == "..") continue;
        if (link && le32(record + 53)) {
            const std::uint32_t block = le32(record + 53);
            if (!loadLongNames()) return false;
            bool inNames = false;
            for (const Extent& range : longNames_)
                if (containsBlock(range.block, range.count, block)) inNames = true;
            std::uint8_t longName[kBlock];
            const std::uint64_t offset = pos - rangeStart;
            const std::uint32_t ownerBlock = ranges[rangeIndex].block + offset / kBlock;
            const std::uint8_t ownerSlot = (offset % kBlock) / kRecord;
            if (!inNames || !image_->readExactlyChecked(std::int64_t(block - 1) * kBlock,
                    longName, sizeof(longName)) || le32(longName) != ownerBlock ||
                longName[4] != ownerSlot || longName[5] != 1) return false;
            const std::string full = fieldName(longName + 6, 505);
            const std::size_t marker = name.find('~');
            if (full.size() <= 48 ||
                (full.compare(0, 38, name, 0, 38) != 0 &&
                 (marker == std::string::npos || full.compare(0, marker, name, 0, marker) != 0)))
                return false;
            name = full;
        }
        if (name.empty() || name == "." || name == ".." ||
            name.find('/') != std::string::npos || !names.insert(name).second) return false;
        Item item;
        item.name = name;
        if (link ? !linkedInode(le32(record + 48), record[52], &item.inode)
                 : !parseInode(record, &item.inode)) return false;
        std::vector<Extent> allocation;
        if (!extents(item.inode, &allocation)) return false;
        items->push_back(std::move(item));
    }
    return true;
}

std::shared_ptr<const std::vector<Qnx4Reader::Item>> Qnx4Reader::directory(const Inode& inode) const {
    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        const auto it = directories_.find(inode.first);
        if (it != directories_.end()) return it->second;
    }
    auto items = std::make_shared<std::vector<Item>>();
    if (!readDirectory(inode, items.get())) return {};
    std::lock_guard<std::mutex> lock(cacheMutex_);
    return directories_.insert(std::make_pair(inode.first, items)).first->second;
}

bool Qnx4Reader::resolve(const std::string& path, Inode* inode) const {
    if (!valid_) return false;
    *inode = root_;
    std::set<std::uint32_t> ancestors;
    ancestors.insert(root_.first);
    std::size_t pos = !path.empty() && path[0] == '/' ? 1 : 0;
    if (pos == path.size()) return true;
    while (pos < path.size()) {
        const std::size_t end = path.find('/', pos);
        const std::string name = path.substr(pos, end == std::string::npos ? end : end - pos);
        const auto items = directory(*inode);
        if (name.empty() || !items) return false;
        const auto it = std::find_if(items->begin(), items->end(),
            [&](const Item& item) { return item.name == name; });
        if (it == items->end()) return false;
        *inode = it->inode;
        if (end == std::string::npos) return true;
        if ((inode->mode & kKindMask) != kDirectory || !ancestors.insert(inode->first).second)
            return false;
        pos = end + 1;
    }
    return false;
}

bool Qnx4Reader::validateDirectory(const std::string& path) const {
    Inode inode;
    return resolve(path, &inode) && bool(directory(inode));
}

bool Qnx4Reader::validateRoot() const {
    return validateDirectory({});
}

std::vector<DiscEntry> Qnx4Reader::list(const std::string& path) const {
    Inode inode;
    std::vector<DiscEntry> entries;
    if (!resolve(path, &inode)) return entries;
    const auto items = directory(inode);
    if (!items) return entries;
    for (const Item& item : *items) {
        const std::uint16_t kind = item.inode.mode & kKindMask;
        DiscEntry entry(item.name, kind == kDirectory, kind == kDirectory ? 0 : item.inode.size);
        if (kind == kFifo) {
            entry.type = "QNX4_FIFO";
            entry.length = 0;
        } else if (kind == kSymlink) entry.type = "QNX4_SYMLINK";
        entries.push_back(std::move(entry));
    }
    return entries;
}

ByteStorePtr Qnx4Reader::openFile(const std::string& path) const {
    Inode inode;
    if (!resolve(path, &inode) || (inode.mode & kKindMask) == kDirectory) return {};
    if ((inode.mode & kKindMask) == kFifo) return std::make_shared<ZeroStore>(0);
    return content(inode);
}

}  // namespace fs
}  // namespace peare

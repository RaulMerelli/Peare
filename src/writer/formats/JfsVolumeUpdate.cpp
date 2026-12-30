#include "JfsVolumeUpdate.h"

#include <QBuffer>
#include <QUuid>
#include <QStringList>

#include <array>
#include <algorithm>
#include <cstring>
#include <ctime>
#include <limits>
#include <map>
#include <set>
#include <vector>

namespace peare {
namespace writer {
namespace {

const std::int64_t kPrimarySuperOffset = 0x8000;
const std::int64_t kSecondarySuperOffset = 0xF000;
const std::int64_t kPrimaryAitOffset = 0xB000;
const std::uint32_t kBlockMapInode = 2;
const std::uint32_t kInodeMapInode = 16;
const std::uint32_t kRootInode = 2;
const std::uint32_t kInodesPerIag = 4096;
const std::uint32_t kInodesPerExtent = 32;
const std::uint32_t kFirstFilesetObjectInode = 4;
const std::uint32_t kExtentsPerIag = 128;
const std::uint32_t kIagInodeExtentOffset = 3072;
const std::uint32_t kInodeSize = 512;
const std::uint32_t kIagSize = 4096;
const std::uint32_t kDmapPageBytes = 4096;
const std::uint32_t kBlocksPerDmap = 8192;
const std::uint32_t kDmapTreeOffset = 16;
const std::uint32_t kDmapTreeLeavesOffset = 33;
const std::uint32_t kDmapTreeLeafIndex = 85;
const std::uint32_t kDmapTreeNodeCount = 341;
const std::uint32_t kDmapControlTreeBytes = 17 + 1365;
const std::uint32_t kDmapWorkingMapOffset = 2048;
const std::uint8_t kBtRoot = 0x01;
const std::uint8_t kBtLeaf = 0x02;
const std::uint8_t kBtInternal = 0x04;
const std::uint8_t kDxdIndex = 0x80;
const std::uint8_t kXadNotRecorded = 0x08;
const std::uint32_t kJfsOs2Flag = 0x40000000U;
const std::uint32_t kJfsDirectoryIndexFlag = 0x00200000U;
const std::uint32_t kOs2DirectoryMode = 0x20000000U;
const std::uint32_t kJfsCleanState = 0;

std::uint16_t readLe16(const std::uint8_t* bytes) {
    return std::uint16_t(bytes[0]) | (std::uint16_t(bytes[1]) << 8);
}

std::uint32_t readLe32(const std::uint8_t* bytes) {
    return std::uint32_t(bytes[0]) | (std::uint32_t(bytes[1]) << 8) |
        (std::uint32_t(bytes[2]) << 16) | (std::uint32_t(bytes[3]) << 24);
}

void writeLe16(std::uint8_t* bytes, std::uint16_t value) {
    bytes[0] = static_cast<std::uint8_t>(value);
    bytes[1] = static_cast<std::uint8_t>(value >> 8);
}

void writeLe32(std::uint8_t* bytes, std::uint32_t value) {
    bytes[0] = static_cast<std::uint8_t>(value);
    bytes[1] = static_cast<std::uint8_t>(value >> 8);
    bytes[2] = static_cast<std::uint8_t>(value >> 16);
    bytes[3] = static_cast<std::uint8_t>(value >> 24);
}

void writeLe64(std::uint8_t* bytes, std::uint64_t value) {
    writeLe32(bytes, static_cast<std::uint32_t>(value));
    writeLe32(bytes + 4, static_cast<std::uint32_t>(value >> 32));
}

std::uint64_t readLe64(const std::uint8_t* bytes) {
    return std::uint64_t(readLe32(bytes)) |
        (std::uint64_t(readLe32(bytes + 4)) << 32);
}

std::uint32_t pxdLength(const std::uint8_t* bytes) {
    return readLe32(bytes) & 0x00FFFFFFU;
}

std::uint64_t pxdAddress(const std::uint8_t* bytes) {
    return (std::uint64_t(readLe32(bytes) >> 24) << 32) |
        readLe32(bytes + 4);
}

std::uint64_t xadOffset(const std::uint8_t* bytes) {
    return (std::uint64_t(bytes[3]) << 32) | readLe32(bytes + 4);
}

struct JfsExtent {
    std::uint64_t logicalBlock = 0;
    std::uint64_t physicalBlock = 0;
    std::uint32_t blockCount = 0;
    std::uint8_t flags = 0;
};

struct JfsInode {
    std::array<std::uint8_t, kInodeSize> raw = {};
    std::uint32_t number = 0;
    std::uint32_t mode = 0;
    std::uint32_t links = 0;
    std::uint64_t size = 0;
    bool valid = false;
};

struct JfsDirectoryRecord {
    std::uint32_t inode = 0;
    QByteArray nameUtf8;
};

struct EncodedJfsEntry {
    QString name;
    std::vector<ushort> characters;
    std::uint32_t inode = 0;
    std::uint32_t leafSlots = 0;
    std::uint32_t internalSlots = 0;
};

struct JfsTreeNodeRef {
    QString firstName;
    JfsBlockRange range;
};

void writePxd(std::uint8_t* bytes, std::uint64_t address,
              std::uint32_t length);

std::uint32_t nameSlotCount(std::size_t length, std::uint32_t headCapacity) {
    return 1 + (length > headCapacity
        ? (static_cast<std::uint32_t>(length - headCapacity) + 14) / 15 : 0);
}

void writeDirectoryName(std::uint8_t* node, std::uint32_t headSlot,
                        std::uint32_t firstCapacity,
                        bool internalEntry,
                        const std::vector<ushort>& characters,
                        std::uint32_t* nextSlot) {
    std::uint8_t* head = node + std::size_t(headSlot) * 32;
    const std::uint32_t firstCount = qMin<std::uint32_t>(
        firstCapacity, static_cast<std::uint32_t>(characters.size()));
    const std::uint32_t continuationCount = nameSlotCount(
        characters.size(), firstCapacity) - 1;
    const std::uint32_t nextOffset = internalEntry ? 8 : 4;
    const std::uint32_t lengthOffset = internalEntry ? 9 : 5;
    const std::uint32_t nameOffset = internalEntry ? 10 : 6;
    head[nextOffset] = continuationCount
        ? static_cast<std::uint8_t>(headSlot + 1)
        : static_cast<std::uint8_t>(-1);
    head[lengthOffset] =
        static_cast<std::uint8_t>(characters.size());
    for (std::uint32_t i = 0; i < firstCount; ++i)
        writeLe16(head + nameOffset + i * 2, characters[i]);
    std::uint32_t copied = firstCount;
    for (std::uint32_t part = 0; part < continuationCount; ++part) {
        const std::uint32_t slot = (*nextSlot)++;
        std::uint8_t* continuation = node + std::size_t(slot) * 32;
        continuation[0] = part + 1 < continuationCount
            ? static_cast<std::uint8_t>(slot + 1)
            : static_cast<std::uint8_t>(-1);
        const std::uint32_t count = qMin<std::uint32_t>(15,
            static_cast<std::uint32_t>(characters.size()) - copied);
        continuation[1] = static_cast<std::uint8_t>(count);
        for (std::uint32_t i = 0; i < count; ++i)
            writeLe16(continuation + 2 + i * 2, characters[copied + i]);
        copied += count;
    }
}

void initializeExternalDtreePage(std::vector<std::uint8_t>* page,
                                 std::uint8_t type,
                                 std::uint32_t entries,
                                 std::uint32_t usedSlots,
                                 const JfsBlockRange& range,
                                 std::uint64_t previous,
                                 std::uint64_t next) {
    page->assign(kDmapPageBytes, 0);
    writeLe64(page->data(), next);
    writeLe64(page->data() + 8, previous);
    (*page)[16] = type;
    (*page)[17] = static_cast<std::uint8_t>(entries);
    (*page)[18] = static_cast<std::uint8_t>(123 - usedSlots);
    (*page)[19] = usedSlots < 123 ? static_cast<std::uint8_t>(1 + usedSlots)
                                  : static_cast<std::uint8_t>(-1);
    (*page)[20] = 128;
    (*page)[21] = 124;
    writePxd(page->data() + 24, range.startBlock, range.blockCount);
    const std::uint32_t firstFree = 1 + usedSlots;
    for (std::uint32_t slot = firstFree; slot < 124; ++slot) {
        std::uint8_t* freeSlot = page->data() + std::size_t(slot) * 32;
        freeSlot[0] = slot + 1 < 124 ? static_cast<std::uint8_t>(slot + 1)
                                     : static_cast<std::uint8_t>(-1);
    }
}

bool readBytes(const peare_jfs_io& io, std::uint64_t offset,
               void* output, std::uint64_t length);
bool blockOffset(std::uint64_t block, std::uint32_t blockSize,
                 std::int64_t* offset);

bool decodeLeafEntry(const std::vector<std::uint8_t>& node, bool root,
                     bool indexed, int slotCount, int slot,
                     JfsDirectoryRecord* result) {
    if (!result || slot <= 0 || slot >= slotCount ||
        std::size_t(slot + 1) * 32 > node.size())
        return false;
    const std::uint8_t* entry = node.data() + std::size_t(slot) * 32;
    const std::uint32_t inode = readLe32(entry);
    int next = static_cast<std::int8_t>(entry[4]);
    const int nameLength = entry[5];
    if (!inode || nameLength <= 0) return false;
    const int firstCapacity = indexed ? 11 : 13;
    std::vector<ushort> chars;
    chars.reserve(std::size_t(nameLength));
    const int firstCount = qMin(nameLength, firstCapacity);
    for (int i = 0; i < firstCount; ++i)
        chars.push_back(ushort(readLe16(entry + 6 + i * 2)));
    std::set<int> visited;
    visited.insert(slot);
    while (int(chars.size()) < nameLength) {
        if (next < 0 || next >= slotCount || !visited.insert(next).second ||
            std::size_t(next + 1) * 32 > node.size())
            return false;
        const std::uint8_t* continuation = node.data() + std::size_t(next) * 32;
        next = static_cast<std::int8_t>(continuation[0]);
        const int count = qMin(nameLength - int(chars.size()), 15);
        for (int i = 0; i < count; ++i)
            chars.push_back(ushort(readLe16(continuation + 2 + i * 2)));
    }
    const QString name = QString::fromUtf16(chars.data(), int(chars.size()));
    if (name.isEmpty() || name == QLatin1String(".") ||
        name == QLatin1String("..")) return false;
    result->inode = inode;
    result->nameUtf8 = name.toUtf8();
    Q_UNUSED(root);
    return !result->nameUtf8.isEmpty();
}

bool appendLeafEntries(const std::vector<std::uint8_t>& node, bool root,
                       bool indexed, std::vector<JfsDirectoryRecord>* output) {
    if (!output || node.size() < 32 || !(node[16] & kBtLeaf) ||
        (root && !(node[16] & kBtRoot)))
        return false;
    const int physicalSlots = int(node.size() / 32);
    int slotCount = root ? 9 : int(node[20]);
    if (slotCount <= 0 || slotCount > physicalSlots) slotCount = physicalSlots;
    const int entryCount = static_cast<std::int8_t>(node[17]);
    if (entryCount < 0 || entryCount > slotCount) return false;
    std::size_t stblOffset = 24;
    if (!root) {
        const int index = static_cast<std::int8_t>(node[21]);
        if (index <= 0 || index >= slotCount) return false;
        stblOffset = std::size_t(index) * 32;
    }
    if (stblOffset + std::size_t(entryCount) > node.size()) return false;
    for (int i = 0; i < entryCount; ++i) {
        const int slot = node[stblOffset + std::size_t(i)];
        JfsDirectoryRecord record;
        if (decodeLeafEntry(node, root, indexed, slotCount, slot, &record))
            output->push_back(record);
    }
    return true;
}

bool decodeInternalChild(const std::vector<std::uint8_t>& node, int slot,
                         int slotCount, std::uint64_t* block,
                         std::uint32_t* blocks) {
    if (!block || !blocks || slot <= 0 || slot >= slotCount ||
        std::size_t(slot + 1) * 32 > node.size())
        return false;
    const std::uint8_t* entry = node.data() + std::size_t(slot) * 32;
    *block = pxdAddress(entry);
    *blocks = pxdLength(entry);
    return *block != 0 && *blocks != 0;
}

bool readDtreePage(const peare_jfs_io& io, std::uint32_t blockSize,
                   std::uint64_t block, std::uint32_t hintedBlocks,
                   std::vector<std::uint8_t>* output) {
    std::int64_t offset = 0;
    if (!output || !blockOffset(block, blockSize, &offset)) return false;
    std::array<std::uint8_t, 32> header = {};
    if (!readBytes(io, std::uint64_t(offset), header.data(), header.size()))
        return false;
    const int maxSlot = header[20];
    std::size_t bytes = 0;
    if (maxSlot == 16 || maxSlot == 32 || maxSlot == 64 || maxSlot == 128)
        bytes = std::size_t(maxSlot) * 32;
    if (!bytes) {
        const std::uint64_t hint = std::uint64_t(hintedBlocks) * blockSize;
        if (hint >= 512 && hint <= kIagSize) bytes = std::size_t(hint);
    }
    if (bytes < 512 || bytes > kIagSize) return false;
    output->resize(bytes);
    return readBytes(io, std::uint64_t(offset), output->data(), bytes);
}

bool collectDtree(const peare_jfs_io& io, std::uint32_t blockSize,
                  bool indexed, const std::vector<std::uint8_t>& node,
                  bool root, std::vector<JfsDirectoryRecord>* records,
                  std::set<std::uint64_t>* visited, unsigned depth) {
    if (!records || !visited || node.size() < 32 || depth > 16) return false;
    const std::uint8_t flags = node[16];
    if (root && !(flags & kBtRoot)) return false;
    if (flags & kBtLeaf)
        return appendLeafEntries(node, root, indexed, records);
    if (!(flags & kBtInternal)) return false;
    const int physicalSlots = int(node.size() / 32);
    int slotCount = root ? 9 : int(node[20]);
    if (slotCount <= 0 || slotCount > physicalSlots) slotCount = physicalSlots;
    const int entryCount = static_cast<std::int8_t>(node[17]);
    if (entryCount <= 0 || entryCount > slotCount) return false;
    std::size_t stblOffset = 24;
    if (!root) {
        const int index = static_cast<std::int8_t>(node[21]);
        if (index <= 0 || index >= slotCount) return false;
        stblOffset = std::size_t(index) * 32;
    }
    if (stblOffset + std::size_t(entryCount) > node.size()) return false;
    bool any = false;
    for (int i = 0; i < entryCount; ++i) {
        const int slot = node[stblOffset + std::size_t(i)];
        if (slot <= 0 || slot >= slotCount ||
            std::size_t(slot + 1) * 32 > node.size())
            continue;
        const std::uint8_t* childDescriptor = node.data() + std::size_t(slot) * 32;
        const std::uint64_t childBlock = pxdAddress(childDescriptor);
        const std::uint32_t childBlocks = pxdLength(childDescriptor);
        if (!childBlock || !childBlocks || !visited->insert(childBlock).second)
            continue;
        std::vector<std::uint8_t> child;
        if (!readDtreePage(io, blockSize, childBlock, childBlocks, &child))
            continue;
        if (collectDtree(io, blockSize, indexed, child, false, records,
                         visited, depth + 1))
            any = true;
    }
    return any;
}

bool collectDtreeBlocks(const peare_jfs_io& io, std::uint32_t blockSize,
                        const std::vector<std::uint8_t>& node, bool root,
                        std::vector<JfsBlockRange>* ranges,
                        std::set<std::uint64_t>* visited, unsigned depth) {
    if (!ranges || !visited || node.size() < 32 || depth > 16) return false;
    const std::uint8_t flags = node[16];
    if ((root && !(flags & kBtRoot)) ||
        (!(flags & kBtLeaf) && !(flags & kBtInternal))) return false;
    if (flags & kBtLeaf) return true;
    const int physicalSlots = int(node.size() / 32);
    int slotCount = root ? 9 : int(node[20]);
    if (slotCount <= 0 || slotCount > physicalSlots) slotCount = physicalSlots;
    const int entryCount = static_cast<std::int8_t>(node[17]);
    if (entryCount <= 0 || entryCount > slotCount) return false;
    const std::size_t stblOffset = root ? 24 :
        std::size_t(static_cast<std::int8_t>(node[21])) * 32;
    if ((!root && (static_cast<std::int8_t>(node[21]) <= 0 ||
                   static_cast<std::int8_t>(node[21]) >= slotCount)) ||
        stblOffset + std::size_t(entryCount) > node.size()) return false;
    for (int i = 0; i < entryCount; ++i) {
        const int slot = node[stblOffset + std::size_t(i)];
        std::uint64_t childBlock = 0;
        std::uint32_t childBlocks = 0;
        if (!decodeInternalChild(node, slot, slotCount, &childBlock,
                                 &childBlocks) ||
            !visited->insert(childBlock).second) return false;
        JfsBlockRange range;
        range.startBlock = childBlock;
        range.blockCount = childBlocks;
        ranges->push_back(range);
        std::vector<std::uint8_t> child;
        if (!readDtreePage(io, blockSize, childBlock, childBlocks, &child) ||
            !collectDtreeBlocks(io, blockSize, child, false, ranges, visited,
                                depth + 1)) return false;
    }
    return true;
}

bool descendToLeftmostLeaf(const peare_jfs_io& io, std::uint32_t blockSize,
                           bool indexed, const std::vector<std::uint8_t>& root,
                           std::vector<std::uint8_t>* leaf) {
    if (!leaf || root.size() < 32) return false;
    std::vector<std::uint8_t> node = root;
    bool isRoot = true;
    std::set<std::uint64_t> visited;
    for (unsigned depth = 0; depth <= 16; ++depth) {
        const std::uint8_t flags = node[16];
        if (isRoot && !(flags & kBtRoot)) return false;
        if (flags & kBtLeaf) {
            *leaf = std::move(node);
            return true;
        }
        if (!(flags & kBtInternal)) return false;
        const int physicalSlots = int(node.size() / 32);
        int slotCount = isRoot ? 9 : int(node[20]);
        if (slotCount <= 0 || slotCount > physicalSlots) slotCount = physicalSlots;
        const int entryCount = static_cast<std::int8_t>(node[17]);
        if (entryCount <= 0) return false;
        std::size_t stblOffset = 24;
        if (!isRoot) {
            const int index = static_cast<std::int8_t>(node[21]);
            if (index <= 0 || index >= slotCount) return false;
            stblOffset = std::size_t(index) * 32;
        }
        if (stblOffset >= node.size()) return false;
        const int slot = node[stblOffset];
        std::uint64_t childBlock = 0;
        std::uint32_t childBlocks = 0;
        if (!decodeInternalChild(node, slot, slotCount, &childBlock,
                                 &childBlocks) ||
            !visited.insert(childBlock).second)
            return false;
        std::vector<std::uint8_t> child;
        if (!readDtreePage(io, blockSize, childBlock, childBlocks, &child))
            return false;
        node.swap(child);
        isRoot = false;
    }
    Q_UNUSED(indexed);
    return false;
}

std::vector<JfsDirectoryRecord> readDirectoryRecords(
        const peare_jfs_io& io, std::uint32_t blockSize, bool indexed,
        const JfsInode& inode) {
    std::vector<JfsDirectoryRecord> records;
    if (!inode.valid || inode.raw.size() < kInodeSize) return records;
    std::vector<std::uint8_t> root(inode.raw.begin() + 224, inode.raw.end());
    std::set<std::uint64_t> visited;
    collectDtree(io, blockSize, indexed, root, true, &records, &visited, 0);
    if (root.size() >= 32 && (root[16] & kBtInternal)) {
        std::vector<std::uint8_t> leaf;
        if (descendToLeftmostLeaf(io, blockSize, indexed, root, &leaf)) {
            std::set<std::uint64_t> visitedLeaves;
            for (std::size_t pages = 0; pages < 100000; ++pages) {
                appendLeafEntries(leaf, false, indexed, &records);
                const std::uint64_t next = readLe64(leaf.data());
                if (!next || !visitedLeaves.insert(next).second) break;
                std::vector<std::uint8_t> nextLeaf;
                if (!readDtreePage(io, blockSize, next, 0, &nextLeaf) ||
                    nextLeaf.size() < 32 || !(nextLeaf[16] & kBtLeaf))
                    break;
                leaf.swap(nextLeaf);
            }
        }
    }
    std::set<std::pair<std::uint32_t, QByteArray> > unique;
    std::vector<JfsDirectoryRecord> result;
    for (const JfsDirectoryRecord& record : records) {
        if (unique.insert(std::make_pair(record.inode, record.nameUtf8)).second)
            result.push_back(record);
    }
    return result;
}

bool readBytes(const peare_jfs_io& io, std::uint64_t offset,
               void* output, std::uint64_t length) {
    return output && io.read && offset <= std::uint64_t(io.size) &&
        length <= std::uint64_t(io.size) - offset &&
        offset <= std::uint64_t((std::numeric_limits<std::int64_t>::max)()) &&
        length <= std::uint64_t((std::numeric_limits<std::int64_t>::max)()) &&
        io.read(io.context, std::int64_t(offset), output, std::int64_t(length));
}

bool blockOffset(std::uint64_t block, std::uint32_t blockSize,
                 std::int64_t* offset) {
    if (!offset || !blockSize || block >
        std::uint64_t((std::numeric_limits<std::int64_t>::max)()) / blockSize)
        return false;
    *offset = std::int64_t(block * blockSize);
    return true;
}

bool parseXtree(const peare_jfs_io& io, std::uint32_t blockSize,
                const std::uint8_t* node, std::size_t nodeSize, bool root,
                std::vector<JfsExtent>* extents,
                std::set<std::uint64_t>* visited, unsigned depth) {
    if (!node || !extents || !visited || nodeSize < 32 || depth > 16)
        return false;
    const std::uint8_t flags = node[16];
    const std::uint16_t next = readLe16(node + 18);
    const std::uint16_t maximum = readLe16(node + 20);
    const std::size_t slotCapacity = nodeSize / 16;
    if ((flags & (kBtLeaf | kBtInternal)) == 0 ||
        (root && !(flags & kBtRoot)) || next < 2 || next > maximum ||
        next > slotCapacity)
        return false;

    for (std::uint16_t slot = 2; slot < next; ++slot) {
        const std::uint8_t* xad = node + std::size_t(slot) * 16;
        const std::uint64_t address = pxdAddress(xad + 8);
        const std::uint32_t length = pxdLength(xad + 8);
        if (!address || !length) return false;
        if (flags & kBtLeaf) {
            JfsExtent extent;
            extent.logicalBlock = xadOffset(xad);
            extent.physicalBlock = address;
            extent.blockCount = length;
            extent.flags = xad[0];
            extents->push_back(extent);
            continue;
        }
        if (!visited->insert(address).second) return false;
        std::int64_t offset = 0;
        if (!blockOffset(address, blockSize, &offset)) return false;
        std::vector<std::uint8_t> child(kIagSize);
        if (!readBytes(io, std::uint64_t(offset), child.data(), child.size()) ||
            !parseXtree(io, blockSize, child.data(), child.size(), false,
                        extents, visited, depth + 1))
            return false;
    }
    return true;
}

std::vector<JfsExtent> inodeExtents(const peare_jfs_io& io,
                                    std::uint32_t blockSize,
                                    const JfsInode& inode) {
    std::vector<JfsExtent> result;
    std::set<std::uint64_t> visited;
    if (!inode.valid || !parseXtree(io, blockSize, inode.raw.data() + 224,
            inode.raw.size() - 224, true, &result, &visited, 0))
        result.clear();
    std::sort(result.begin(), result.end(), [](const JfsExtent& left,
                                               const JfsExtent& right) {
        return left.logicalBlock < right.logicalBlock;
    });
    for (std::size_t i = 1; i < result.size(); ++i) {
        const JfsExtent& previous = result[i - 1];
        if (result[i].logicalBlock < previous.logicalBlock + previous.blockCount)
            return std::vector<JfsExtent>();
    }
    return result;
}

bool collectXtreePages(const peare_jfs_io& io, std::uint32_t blockSize,
                       const std::uint8_t* node, std::size_t nodeSize,
                       bool root, std::vector<JfsBlockRange>* pages,
                       std::set<std::uint64_t>* visited, unsigned depth) {
    if (!node || !pages || !visited || nodeSize < 32 || depth > 16)
        return false;
    const std::uint8_t flags = node[16];
    const std::uint16_t next = readLe16(node + 18);
    const std::uint16_t maximum = readLe16(node + 20);
    if ((flags & (kBtLeaf | kBtInternal)) == 0 ||
        (root && !(flags & kBtRoot)) || next < 2 || next > maximum ||
        next > nodeSize / 16)
        return false;
    if (flags & kBtLeaf) return true;
    for (std::uint16_t slot = 2; slot < next; ++slot) {
        const std::uint8_t* xad = node + std::size_t(slot) * 16;
        const std::uint64_t address = pxdAddress(xad + 8);
        const std::uint32_t length = pxdLength(xad + 8);
        if (!address || !length || (xad[0] & 0x10U) ||
            !visited->insert(address).second)
            return false;
        JfsBlockRange range;
        range.startBlock = address;
        range.blockCount = length;
        pages->push_back(range);
        std::int64_t offset = 0;
        std::vector<std::uint8_t> child(kIagSize);
        if (!blockOffset(address, blockSize, &offset) ||
            !readBytes(io, std::uint64_t(offset), child.data(), child.size()) ||
            !collectXtreePages(io, blockSize, child.data(), child.size(), false,
                               pages, visited, depth + 1))
            return false;
    }
    return true;
}

bool mapLogicalBlock(const std::vector<JfsExtent>& extents,
                     std::uint64_t logical, std::uint64_t* physical) {
    for (const JfsExtent& extent : extents) {
        if (logical >= extent.logicalBlock &&
            logical - extent.logicalBlock < extent.blockCount &&
            !(extent.flags & kXadNotRecorded)) {
            if (physical) *physical = extent.physicalBlock +
                logical - extent.logicalBlock;
            return true;
        }
    }
    return false;
}

bool readMappedBytes(const peare_jfs_io& io, std::uint32_t blockSize,
                     const std::vector<JfsExtent>& extents,
                     std::uint64_t position, void* output,
                     std::uint64_t length);

bool locateFilesetInode(const peare_jfs_io& io, std::uint32_t blockSize,
                        const std::vector<JfsExtent>& inodeMap,
                        std::uint32_t number, std::uint64_t* offset) {
    if (!offset || !blockSize || kIagSize % blockSize) return false;
    const std::uint32_t iagNumber = number / kInodesPerIag;
    const std::uint32_t relative = number % kInodesPerIag;
    const std::uint32_t extentNumber = relative / kInodesPerExtent;
    const std::uint32_t withinExtent = relative % kInodesPerExtent;
    if (extentNumber >= kExtentsPerIag) return false;
    const std::uint64_t blocksPerIag = kIagSize / blockSize;
    const std::uint64_t firstIagBlock =
        (std::uint64_t(iagNumber) + 1) * blocksPerIag;
    std::array<std::uint8_t, kIagSize> iag = {};
    if (!readMappedBytes(io, blockSize, inodeMap,
            firstIagBlock * blockSize, iag.data(), iag.size()) ||
        readLe32(iag.data() + 8) != iagNumber)
        return false;
    const std::uint8_t* pxd = iag.data() + kIagInodeExtentOffset +
        std::size_t(extentNumber) * 8;
    const std::uint32_t extentBlocks = pxdLength(pxd);
    const std::uint64_t extentBlock = pxdAddress(pxd);
    const std::uint64_t inodeByte = std::uint64_t(withinExtent) * kInodeSize;
    std::int64_t extentOffset = 0;
    if (!extentBlock || extentBlocks <
            (kInodesPerExtent * kInodeSize + blockSize - 1) / blockSize ||
        inodeByte + kInodeSize > std::uint64_t(extentBlocks) * blockSize ||
        !blockOffset(extentBlock, blockSize, &extentOffset) ||
        std::uint64_t(extentOffset) >
            std::uint64_t((std::numeric_limits<std::int64_t>::max)()) - inodeByte)
        return false;
    *offset = std::uint64_t(extentOffset) + inodeByte;
    return *offset <= std::uint64_t(io.size) &&
        kInodeSize <= std::uint64_t(io.size) - *offset;
}

void writePxd(std::uint8_t* bytes, std::uint64_t address,
              std::uint32_t length) {
    writeLe32(bytes, (std::uint32_t(address >> 32) << 24) |
        (length & 0x00FFFFFFU));
    writeLe32(bytes + 4, static_cast<std::uint32_t>(address));
}

void writeXad(std::uint8_t* bytes, std::uint64_t logical,
              std::uint64_t physical, std::uint32_t length) {
    bytes[0] = 0;
    bytes[1] = 0;
    bytes[2] = 0;
    bytes[3] = static_cast<std::uint8_t>(logical >> 32);
    writeLe32(bytes + 4, static_cast<std::uint32_t>(logical));
    bytes[8] = static_cast<std::uint8_t>(length);
    bytes[9] = static_cast<std::uint8_t>(length >> 8);
    bytes[10] = static_cast<std::uint8_t>(length >> 16);
    bytes[11] = static_cast<std::uint8_t>(physical >> 32);
    writeLe32(bytes + 12, static_cast<std::uint32_t>(physical));
}

void initializeExtentInode(std::uint8_t* inode, std::uint32_t stamp,
                           std::uint32_t fileset, std::uint32_t number,
                           std::uint64_t inodeExtent, std::uint64_t size,
                           std::uint64_t blocks, std::uint32_t mode,
                           std::uint64_t dataBlock, std::uint32_t dataBlocks) {
    std::memset(inode, 0, kInodeSize);
    writeLe32(inode, stamp);
    writeLe32(inode + 4, fileset);
    writeLe32(inode + 8, number);
    writeLe32(inode + 12, 1);
    writePxd(inode + 16, inodeExtent, 4);
    writeLe64(inode + 24, size);
    writeLe64(inode + 32, blocks);
    writeLe32(inode + 40, 1);
    writeLe32(inode + 52, mode);
    const std::uint32_t now = static_cast<std::uint32_t>(std::time(nullptr));
    writeLe32(inode + 56, now);
    writeLe32(inode + 64, now);
    writeLe32(inode + 72, now);
    writeLe32(inode + 80, now);
    std::uint8_t* tree = inode + 224;
    tree[16] = kDxdIndex | kBtRoot | kBtLeaf;
    writeLe16(tree + 18, dataBlocks ? 3 : 2);
    writeLe16(tree + 20, 18);
    if (dataBlocks) writeXad(tree + 32, 0, dataBlock, dataBlocks);
}

void initializeInodeMap(std::array<std::uint8_t, 8192>* map,
                        std::uint64_t inodeExtentBlock,
                        std::uint32_t allocationGroupSize,
                        std::uint32_t usedInodes) {
    map->fill(0);
    std::uint8_t* control = map->data();
    writeLe32(control, -1);
    writeLe32(control + 4, 1);
    writeLe32(control + 8, 32);
    writeLe32(control + 12, 32 - usedInodes);
    writeLe32(control + 16, 4);
    writeLe32(control + 20, 2);
    std::uint8_t* iag = map->data() + kIagSize;
    writeLe64(iag, (inodeExtentBlock / allocationGroupSize) * allocationGroupSize);
    writeLe32(iag + 8, 0);
    writeLe32(iag + 12, 0xFFFFFFFFU);
    writeLe32(iag + 16, 0xFFFFFFFFU);
    writeLe32(iag + 20, 0xFFFFFFFFU);
    writeLe32(iag + 24, 0xFFFFFFFFU);
    writeLe32(iag + 28, 0xFFFFFFFFU);
    writeLe32(iag + 64, 32 - usedInodes);
    writeLe32(iag + 68, 127);
    writeLe32(iag + 2048, usedInodes == 5 ? 0xF8008000U : 0xF0000000U);
    writeLe32(iag + 2560, readLe32(iag + 2048));
    writeLe32(iag + 32, 0x7FFFFFFFU);
    writeLe32(iag + 48, 0x80000000U);
    writePxd(iag + kIagInodeExtentOffset, inodeExtentBlock, 4);
    for (std::uint32_t ag = 0; ag < 128; ++ag) {
        std::uint8_t* entry = control + 2048 + std::size_t(ag) * 16;
        writeLe32(entry, ag == inodeExtentBlock / allocationGroupSize ? 0 : 0xFFFFFFFFU);
        writeLe32(entry + 4, ag == inodeExtentBlock / allocationGroupSize ? 0 : 0xFFFFFFFFU);
        writeLe32(entry + 8, ag == inodeExtentBlock / allocationGroupSize ? 32 : 0);
        writeLe32(entry + 12, ag == inodeExtentBlock / allocationGroupSize
            ? 32 - usedInodes : 0);
    }
}

bool readMappedBytes(const peare_jfs_io& io, std::uint32_t blockSize,
                     const std::vector<JfsExtent>& extents,
                     std::uint64_t position, void* output,
                     std::uint64_t length) {
    if ((!output && length) || !blockSize ||
        position > std::uint64_t((std::numeric_limits<std::int64_t>::max)()) ||
        length > std::uint64_t((std::numeric_limits<std::int64_t>::max)()) - position)
        return false;
    std::uint8_t* bytes = static_cast<std::uint8_t*>(output);
    std::uint64_t copied = 0;
    while (copied < length) {
        const std::uint64_t fileOffset = position + copied;
        const std::uint64_t logicalBlock = fileOffset / blockSize;
        const std::uint64_t inBlock = fileOffset % blockSize;
        const std::uint64_t chunk = qMin<std::uint64_t>(length - copied,
                                                        blockSize - inBlock);
        std::uint64_t physicalBlock = 0;
        std::int64_t physicalOffset = 0;
        if (!mapLogicalBlock(extents, logicalBlock, &physicalBlock) ||
            !blockOffset(physicalBlock, blockSize, &physicalOffset) ||
            std::uint64_t(physicalOffset) >
                std::uint64_t((std::numeric_limits<std::int64_t>::max)()) - inBlock ||
            !readBytes(io, std::uint64_t(physicalOffset) + inBlock,
                       bytes + copied, chunk))
            return false;
        copied += chunk;
    }
    return true;
}

bool writeMappedBytes(const peare_jfs_io& io, std::uint32_t blockSize,
                      const std::vector<JfsExtent>& extents,
                      std::uint64_t position, const void* input,
                      std::uint64_t length) {
    if ((!input && length) || !io.write || !blockSize ||
        position > std::uint64_t((std::numeric_limits<std::int64_t>::max)()) ||
        length > std::uint64_t((std::numeric_limits<std::int64_t>::max)()) - position)
        return false;
    const std::uint8_t* bytes = static_cast<const std::uint8_t*>(input);
    std::uint64_t copied = 0;
    while (copied < length) {
        const std::uint64_t fileOffset = position + copied;
        const std::uint64_t logicalBlock = fileOffset / blockSize;
        const std::uint64_t inBlock = fileOffset % blockSize;
        const std::uint64_t chunk = qMin<std::uint64_t>(length - copied,
                                                        blockSize - inBlock);
        std::uint64_t physicalBlock = 0;
        std::int64_t physicalOffset = 0;
        if (!mapLogicalBlock(extents, logicalBlock, &physicalBlock) ||
            !blockOffset(physicalBlock, blockSize, &physicalOffset) ||
            std::uint64_t(physicalOffset) >
                std::uint64_t((std::numeric_limits<std::int64_t>::max)()) - inBlock ||
            !io.write(io.context, physicalOffset + std::int64_t(inBlock),
                      bytes + copied, std::int64_t(chunk)))
            return false;
        copied += chunk;
    }
    return true;
}

std::uint32_t countSetBits(std::uint32_t value) {
    std::uint32_t count = 0;
    while (value) {
        value &= value - 1;
        ++count;
    }
    return count;
}

std::int8_t maximumFreeBuddy(std::uint32_t allocated) {
    if (allocated == 0) return 5;
    if (allocated == 0xFFFFFFFFU) return -1;
    std::int8_t result = -1;
    for (std::uint32_t level = 0; level < 5; ++level) {
        const std::uint32_t run = 1U << level;
        const std::uint32_t mask = (1U << run) - 1U;
        for (std::uint32_t start = 0; start < 32; start += run) {
            const std::uint32_t shift = 32 - start - run;
            if (((allocated >> shift) & mask) == 0)
                result = static_cast<std::int8_t>(level);
        }
    }
    return result;
}

bool buildDmapSummaryTree(const std::array<std::uint8_t, kDmapPageBytes>& page,
                          std::array<std::int8_t, kDmapTreeNodeCount>* tree) {
    if (!tree) return false;
    if (readLe32(page.data() + kDmapTreeOffset) != 256 ||
        readLe32(page.data() + kDmapTreeOffset + 4) != 8 ||
        readLe32(page.data() + kDmapTreeOffset + 8) != kDmapTreeLeafIndex ||
        readLe32(page.data() + kDmapTreeOffset + 12) != 4 ||
        static_cast<std::int8_t>(page[kDmapTreeOffset + 16]) != 5)
        return false;

    tree->fill(0);
    for (std::uint32_t word = 0; word < 256; ++word) {
        const std::uint32_t allocated = readLe32(
            page.data() + kDmapWorkingMapOffset + word * 4);
        (*tree)[kDmapTreeLeafIndex + word] = maximumFreeBuddy(allocated);
    }
    for (std::uint32_t level = 5, buddySize = 1;
         level < 13; ++level, buddySize <<= 1) {
        const std::uint32_t pairSize = buddySize << 1;
        for (std::uint32_t left = 0; left < 256; left += pairSize) {
            const std::uint32_t leftIndex = kDmapTreeLeafIndex + left;
            const std::uint32_t rightIndex = leftIndex + buddySize;
            if ((*tree)[leftIndex] == static_cast<std::int8_t>(level) &&
                (*tree)[rightIndex] == static_cast<std::int8_t>(level)) {
                (*tree)[leftIndex] = static_cast<std::int8_t>(level + 1);
                (*tree)[rightIndex] = -1;
            }
        }
    }
    std::uint32_t childStart = kDmapTreeLeafIndex;
    std::uint32_t parentCount = 64;
    while (parentCount) {
        const std::uint32_t parentStart = (childStart - 1) / 4;
        for (std::uint32_t parent = 0; parent < parentCount; ++parent) {
            std::int8_t maximum = (*tree)[childStart + parent * 4];
            for (std::uint32_t child = 1; child < 4; ++child)
                maximum = (std::max)(maximum,
                    (*tree)[childStart + parent * 4 + child]);
            (*tree)[parentStart + parent] = maximum;
        }
        childStart = parentStart;
        parentCount >>= 2;
    }
    return true;
}

bool rebuildDmapSummaryTree(std::array<std::uint8_t, kDmapPageBytes>* page) {
    if (!page) return false;
    std::array<std::int8_t, kDmapTreeNodeCount> tree = {};
    if (!buildDmapSummaryTree(*page, &tree)) return false;
    for (std::uint32_t node = 0; node < kDmapTreeNodeCount; ++node)
        (*page)[kDmapTreeLeavesOffset + node] =
            static_cast<std::uint8_t>(tree[node]);
    return true;
}

bool validateDmapSummaryTree(const std::array<std::uint8_t, kDmapPageBytes>& page,
                             std::uint32_t* firstMismatch = 0,
                             std::int32_t* actualMismatch = 0,
                             std::int32_t* expectedMismatch = 0) {
    std::array<std::uint8_t, kDmapPageBytes> rebuilt = page;
    if (!rebuildDmapSummaryTree(&rebuilt)) return false;
    for (std::uint32_t node = 0; node < kDmapTreeNodeCount; ++node) {
        const std::int8_t actual = static_cast<std::int8_t>(
            page[kDmapTreeLeavesOffset + node]);
        const std::int8_t expected = static_cast<std::int8_t>(
            rebuilt[kDmapTreeLeavesOffset + node]);
        if (actual != expected) {
            if (firstMismatch) *firstMismatch = node;
            if (actualMismatch) *actualMismatch = actual;
            if (expectedMismatch) *expectedMismatch = expected;
            return false;
        }
    }
    return true;
}

bool validateDmapPages(const peare_jfs_io& io, std::uint32_t blockSize,
                       const std::vector<JfsExtent>& extents,
                       JfsBlockMapInfo* info, QString* error) {
    if (!info || !blockSize || kDmapPageBytes % blockSize ||
        !info->blocksPerPage)
        return false;
    const std::uint64_t pageCount =
        (info->blockCount + kBlocksPerDmap - 1) / kBlocksPerDmap;
    if (!info->allocationGroupSize ||
        info->allocationGroupSize % kBlocksPerDmap) {
        if (error) *error = QStringLiteral("The JFS allocation-group size is invalid.");
        return false;
    }
    std::vector<std::uint64_t> verifiedGroupFree(info->allocationGroupCount, 0);
    const std::uint64_t firstPage = 4 * info->blocksPerPage;
    std::uint64_t totalFree = 0;
    std::uint64_t totalPersistentFree = 0;
    std::array<std::uint8_t, kDmapPageBytes> page = {};
    for (std::uint64_t index = 0; index < pageCount; ++index) {
        const std::uint64_t logicalPage = firstPage + index * info->blocksPerPage +
            (index >> 10) * info->blocksPerPage +
            (index >> 20) * info->blocksPerPage;
        if (logicalPage > std::uint64_t((std::numeric_limits<std::int64_t>::max)()) /
                blockSize ||
            !readMappedBytes(io, blockSize, extents, logicalPage * blockSize,
                             page.data(), page.size())) {
            if (error) *error = QStringLiteral("Cannot read JFS dmap page %1 at logical block %2.")
                .arg(qulonglong(index)).arg(qulonglong(logicalPage));
            return false;
        }
        const std::uint64_t start = readLe64(page.data() + 8);
        const std::uint32_t blocks = readLe32(page.data());
        const std::uint32_t declaredFree = readLe32(page.data() + 4);
        const std::uint64_t expectedStart = index * kBlocksPerDmap;
        const std::uint32_t expectedBlocks = static_cast<std::uint32_t>(
            qMin<std::uint64_t>(kBlocksPerDmap, info->blockCount - expectedStart));
        if (start != expectedStart || blocks != expectedBlocks ||
            declaredFree > blocks) {
            if (error) *error = QStringLiteral(
                "Invalid JFS dmap page %1: start=%2 blocks=%3 free=%4.")
                .arg(qulonglong(index)).arg(qulonglong(start)).arg(blocks)
                .arg(declaredFree);
            return false;
        }
        std::uint64_t free = 0;
        std::uint64_t persistentFree = 0;
        const std::uint32_t words = (blocks + 31) / 32;
        for (std::uint32_t wordIndex = 0; wordIndex < words; ++wordIndex) {
            const std::uint32_t remaining = blocks - wordIndex * 32;
            const std::uint32_t validBits = qMin<std::uint32_t>(32, remaining);
            const std::uint32_t mask = validBits == 32 ? 0xFFFFFFFFU
                : 0xFFFFFFFFU << (32 - validBits);
            const std::uint32_t allocated = readLe32(
                page.data() + kDmapWorkingMapOffset + wordIndex * 4) & mask;
            const std::uint32_t persistentAllocated = readLe32(
                page.data() + 3072 + wordIndex * 4) & mask;
            free += validBits - countSetBits(allocated);
            persistentFree += validBits - countSetBits(persistentAllocated);
        }
        if (free != declaredFree) {
            if (error) *error = QStringLiteral(
                "JFS dmap page %1 bitmap free count is %2, header says %3.")
                .arg(qulonglong(index)).arg(qulonglong(free)).arg(declaredFree);
            return false;
        }
        totalFree += free;
        totalPersistentFree += persistentFree;
        const std::uint64_t group = expectedStart / info->allocationGroupSize;
        if (group >= verifiedGroupFree.size()) {
            if (error) *error = QStringLiteral("A JFS dmap lies outside the allocation groups.");
            return false;
        }
        verifiedGroupFree[std::size_t(group)] += free;
    }
    for (std::size_t group = 0; group < verifiedGroupFree.size(); ++group) {
        if (verifiedGroupFree[group] != info->allocationGroupFreeCounts[group])
            ++info->allocationGroupBitmapMismatches;
    }
    info->verifiedFreeBlocks = totalFree;
    info->verifiedPersistentFreeBlocks = totalPersistentFree;
    info->verifiedDmapPages = pageCount;
    info->verifiedAllocationGroupFreeCounts = verifiedGroupFree;
    info->dmapSummaryTreeMismatches = 0;
    info->firstDmapSummaryMismatchPage = 0;
    info->firstDmapSummaryMismatchNode = 0;
    info->firstDmapSummaryMismatchActual = 0;
    info->firstDmapSummaryMismatchExpected = 0;
    for (std::uint64_t index = 0; index < pageCount; ++index) {
        const std::uint64_t logicalPage = firstPage +
            index * info->blocksPerPage +
            (index >> 10) * info->blocksPerPage +
            (index >> 20) * info->blocksPerPage;
        if (!readMappedBytes(io, blockSize, extents,
                logicalPage * blockSize, page.data(), page.size()))
            return false;
        std::uint32_t node = 0;
        std::int32_t actual = 0;
        std::int32_t expected = 0;
        if (!validateDmapSummaryTree(page, &node, &actual, &expected)) {
            if (!info->dmapSummaryTreeMismatches) {
                info->firstDmapSummaryMismatchPage = index;
                info->firstDmapSummaryMismatchNode = node;
                info->firstDmapSummaryMismatchActual = actual;
                info->firstDmapSummaryMismatchExpected = expected;
            }
            ++info->dmapSummaryTreeMismatches;
        }
    }
    return true;
}

bool makeControlPage(const std::vector<std::int8_t>& leaves,
                     std::uint32_t level,
                     std::array<std::uint8_t, kDmapPageBytes>* page,
                     std::int8_t* root) {
    if (!page || !root || leaves.size() > 1024 || level > 2) return false;
    std::array<std::int8_t, 1365> tree = {};
    tree.fill(-1);
    for (std::size_t i = 0; i < leaves.size(); ++i)
        tree[341 + i] = leaves[i];
    const std::uint32_t minimum = 13 + 10 * level;
    for (std::uint32_t freeLevel = minimum, buddySize = 1;
         freeLevel < minimum + 10; ++freeLevel, buddySize <<= 1) {
        const std::uint32_t pairSize = buddySize << 1;
        for (std::uint32_t left = 0; left < 1024; left += pairSize) {
            const std::uint32_t leftIndex = 341 + left;
            const std::uint32_t rightIndex = leftIndex + buddySize;
            if (tree[leftIndex] == static_cast<std::int8_t>(freeLevel) &&
                tree[rightIndex] == static_cast<std::int8_t>(freeLevel)) {
                tree[leftIndex] = static_cast<std::int8_t>(freeLevel + 1);
                tree[rightIndex] = -1;
            }
        }
    }
    std::uint32_t childStart = 341;
    std::uint32_t parentCount = 256;
    while (parentCount) {
        const std::uint32_t parentStart = (childStart - 1) / 4;
        for (std::uint32_t parent = 0; parent < parentCount; ++parent) {
            std::int8_t maximum = tree[childStart + parent * 4];
            for (std::uint32_t child = 1; child < 4; ++child)
                maximum = (std::max)(maximum,
                    tree[childStart + parent * 4 + child]);
            tree[parentStart + parent] = maximum;
        }
        childStart = parentStart;
        parentCount >>= 2;
    }
    page->fill(0);
    writeLe32(page->data(), 1024);
    writeLe32(page->data() + 4, 10);
    writeLe32(page->data() + 8, 341);
    writeLe32(page->data() + 12, 5);
    (*page)[16] = static_cast<std::uint8_t>(minimum);
    for (std::size_t i = 0; i < tree.size(); ++i)
        (*page)[17 + i] = static_cast<std::uint8_t>(tree[i]);
    *root = tree[0];
    return true;
}

std::uint64_t dmapLogicalPage(std::uint64_t index,
                             std::uint32_t blocksPerPage) {
    return 4 * std::uint64_t(blocksPerPage) + index * blocksPerPage +
        (index >> 10) * blocksPerPage + (index >> 20) * blocksPerPage;
}

std::uint64_t controlLogicalPage(std::uint32_t level,
                                 std::uint64_t index,
                                 std::uint32_t blocksPerPage) {
    if (level == 0)
        return (3 + index * 1024 + index + (index >> 10)) * blocksPerPage;
    if (level == 1)
        return (2 + index * 1048576 + index * 1024 + index) * blocksPerPage;
    return blocksPerPage;
}

bool validateDmapControlTrees(const peare_jfs_io& io,
                              std::uint32_t blockSize,
                              const std::vector<JfsExtent>& extents,
                              JfsBlockMapInfo* info) {
    if (!info || !info->blocksPerPage) return false;
    info->dmapControlTreeMismatches = 0;
    info->dmapFirstControlTreeMismatch = 0;
    info->dmapFirstControlTreeMismatchLevel = 0;
    const auto recordMismatch = [info](std::uint32_t level,
                                       std::uint64_t index,
                                       std::uint64_t logicalPage) {
        if (!info->dmapControlTreeMismatches) {
            info->dmapFirstControlTreeMismatch = logicalPage;
            info->dmapFirstControlTreeMismatchLevel = level;
        }
        ++info->dmapControlTreeMismatches;
        Q_UNUSED(index);
    };
    const std::uint64_t dmapCount =
        (info->blockCount + kBlocksPerDmap - 1) / kBlocksPerDmap;
    const std::uint64_t l0Count = (dmapCount + 1023) / 1024;
    std::vector<std::int8_t> dmapRoots;
    dmapRoots.reserve(std::size_t(dmapCount));
    std::array<std::uint8_t, kDmapPageBytes> page = {};
    for (std::uint64_t index = 0; index < dmapCount; ++index) {
        if (!readMappedBytes(io, blockSize, extents,
                dmapLogicalPage(index, info->blocksPerPage) * blockSize,
                page.data(), page.size()))
            return false;
        dmapRoots.push_back(static_cast<std::int8_t>(page[kDmapTreeLeavesOffset]));
    }
    std::vector<std::int8_t> l0Roots;
    l0Roots.reserve(std::size_t(l0Count));
    for (std::uint64_t index = 0; index < l0Count; ++index) {
        std::vector<std::int8_t> leaves(1024, -1);
        const std::uint64_t first = index * 1024;
        const std::uint64_t count = qMin<std::uint64_t>(1024, dmapCount - first);
        for (std::uint64_t i = 0; i < count; ++i)
            leaves[std::size_t(i)] = dmapRoots[std::size_t(first + i)];
        std::array<std::uint8_t, kDmapPageBytes> expected = {};
        std::int8_t root = -1;
        const std::uint64_t logicalPage =
            controlLogicalPage(0, index, info->blocksPerPage);
        if (!makeControlPage(leaves, 0, &expected, &root) ||
            !readMappedBytes(io, blockSize, extents,
                logicalPage * blockSize, page.data(), page.size()))
            return false;
        if (std::memcmp(page.data(), expected.data(),
                        kDmapControlTreeBytes) != 0) {
            recordMismatch(0, index,
                           logicalPage);
        }
        l0Roots.push_back(root);
    }
    if (l0Count <= 1) return true;
    const std::uint64_t l1Count = (l0Count + 1023) / 1024;
    std::vector<std::int8_t> l1Roots;
    l1Roots.reserve(std::size_t(l1Count));
    for (std::uint64_t index = 0; index < l1Count; ++index) {
        std::vector<std::int8_t> leaves(1024, -1);
        const std::uint64_t first = index * 1024;
        const std::uint64_t count = qMin<std::uint64_t>(1024, l0Count - first);
        for (std::uint64_t i = 0; i < count; ++i)
            leaves[std::size_t(i)] = l0Roots[std::size_t(first + i)];
        std::array<std::uint8_t, kDmapPageBytes> expected = {};
        std::int8_t root = -1;
        const std::uint64_t logicalPage =
            controlLogicalPage(1, index, info->blocksPerPage);
        if (!makeControlPage(leaves, 1, &expected, &root) ||
            !readMappedBytes(io, blockSize, extents,
                logicalPage * blockSize, page.data(), page.size()))
            return false;
        if (std::memcmp(page.data(), expected.data(),
                        kDmapControlTreeBytes) != 0) {
            recordMismatch(1, index,
                           logicalPage);
        }
        l1Roots.push_back(root);
    }
    if (l1Count <= 1) return true;
    const std::uint64_t l2Count = (l1Count + 1023) / 1024;
    for (std::uint64_t index = 0; index < l2Count; ++index) {
        std::vector<std::int8_t> leaves(1024, -1);
        const std::uint64_t first = index * 1024;
        const std::uint64_t count = qMin<std::uint64_t>(1024, l1Count - first);
        for (std::uint64_t i = 0; i < count; ++i)
            leaves[std::size_t(i)] = l1Roots[std::size_t(first + i)];
        std::array<std::uint8_t, kDmapPageBytes> expected = {};
        std::int8_t root = -1;
        const std::uint64_t logicalPage =
            controlLogicalPage(2, index, info->blocksPerPage);
        if (!makeControlPage(leaves, 2, &expected, &root) ||
            !readMappedBytes(io, blockSize, extents,
                logicalPage * blockSize, page.data(), page.size()))
            return false;
        if (std::memcmp(page.data(), expected.data(),
                        kDmapControlTreeBytes) != 0) {
            recordMismatch(2, index,
                           logicalPage);
        }
    }
    return true;
}

JfsInode readAggregateInode(const peare_jfs_io& io, std::uint64_t aitBlock,
                            std::uint32_t number) {
    JfsInode inode;
    std::uint64_t offset = kPrimaryAitOffset;
    if (aitBlock && aitBlock > std::uint64_t(kPrimaryAitOffset))
        offset = aitBlock;
    if (number >= 32 || offset > std::uint64_t((std::numeric_limits<std::int64_t>::max)()) -
            std::uint64_t(number) * kInodeSize)
        return inode;
    offset += std::uint64_t(number) * kInodeSize;
    if (!readBytes(io, offset, inode.raw.data(), inode.raw.size())) return JfsInode();
    inode.number = readLe32(inode.raw.data() + 8);
    inode.size = readLe64(inode.raw.data() + 24);
    inode.links = readLe32(inode.raw.data() + 40);
    inode.mode = readLe32(inode.raw.data() + 52);
    inode.valid = inode.number == number && inode.links != 0;
    return inode.valid ? inode : JfsInode();
}

JfsInode readFilesetInode(const peare_jfs_io& io, std::uint32_t blockSize,
                          const std::vector<JfsExtent>& inodeMap,
                          std::uint32_t number) {
    JfsInode inode;
    const std::uint32_t iagNumber = number / kInodesPerIag;
    const std::uint32_t relative = number % kInodesPerIag;
    const std::uint32_t extentNumber = relative / kInodesPerExtent;
    const std::uint32_t withinExtent = relative % kInodesPerExtent;
    if (extentNumber >= kExtentsPerIag || !blockSize || kIagSize % blockSize)
        return inode;
    const std::uint64_t blocksPerIag = kIagSize / blockSize;
    const std::uint64_t firstIagBlock =
        (std::uint64_t(iagNumber) + 1) * blocksPerIag;
    std::vector<std::uint8_t> iag(kIagSize);
    for (std::uint64_t i = 0; i < blocksPerIag; ++i) {
        std::uint64_t physical = 0;
        std::int64_t offset = 0;
        if (!mapLogicalBlock(inodeMap, firstIagBlock + i, &physical) ||
            !blockOffset(physical, blockSize, &offset) ||
            !readBytes(io, std::uint64_t(offset), iag.data() + i * blockSize,
                       blockSize))
            return JfsInode();
    }
    const std::size_t descriptor = kIagInodeExtentOffset +
        std::size_t(extentNumber) * 8;
    const std::uint32_t extentBlocks = pxdLength(iag.data() + descriptor);
    const std::uint64_t extentBlock = pxdAddress(iag.data() + descriptor);
    const std::uint32_t requiredBlocks =
        (kInodesPerExtent * kInodeSize + blockSize - 1) / blockSize;
    if (!extentBlock || extentBlocks < requiredBlocks) return JfsInode();
    std::int64_t extentOffset = 0;
    if (!blockOffset(extentBlock, blockSize, &extentOffset)) return JfsInode();
    const std::uint64_t inodeOffset = std::uint64_t(withinExtent) * kInodeSize;
    if (inodeOffset + kInodeSize > std::uint64_t(extentBlocks) * blockSize ||
        std::uint64_t(extentOffset) > std::uint64_t((std::numeric_limits<std::int64_t>::max)()) -
            inodeOffset)
        return JfsInode();
    if (!readBytes(io, std::uint64_t(extentOffset) + inodeOffset,
                   inode.raw.data(), inode.raw.size()))
        return JfsInode();
    inode.number = readLe32(inode.raw.data() + 8);
    inode.size = readLe64(inode.raw.data() + 24);
    inode.links = readLe32(inode.raw.data() + 40);
    inode.mode = readLe32(inode.raw.data() + 52);
    inode.valid = inode.number == number && inode.links != 0;
    return inode.valid ? inode : JfsInode();
}

bool loadFilesetRoot(const peare_jfs_io& io, const JfsVolumeInfo& info,
                     std::uint64_t aitBlock, std::vector<JfsExtent>* inodeMap) {
    if (!inodeMap) return false;
    const JfsInode imapInode = readAggregateInode(io, aitBlock, kInodeMapInode);
    const std::vector<JfsExtent> candidate = inodeExtents(io, info.blockSize,
                                                          imapInode);
    if (candidate.empty()) return false;
    const JfsInode root = readFilesetInode(io, info.blockSize, candidate, kRootInode);
    const bool posixDirectory = (root.mode & 0xF000U) == 0x4000U;
    const bool os2Directory = info.os2CaseInsensitive &&
        (root.mode & 0x20000000U) != 0;
    if (!root.valid || (!posixDirectory && !os2Directory)) return false;
    *inodeMap = candidate;
    return true;
}

bool parseSuperblock(const std::array<std::uint8_t, 184>& bytes,
                     std::int64_t volumeSize, JfsVolumeInfo* info) {
    if (std::memcmp(bytes.data(), "JFS1", 4) != 0) return false;
    const std::uint32_t version = readLe32(bytes.data() + 4);
    const std::uint32_t blockSize = readLe32(bytes.data() + 16);
    const std::uint16_t blockShift = readLe16(bytes.data() + 20);
    const std::uint32_t physicalBlockSize = readLe32(bytes.data() + 24);
    const std::uint16_t physicalBlockShift = readLe16(bytes.data() + 28);
    const std::uint64_t aggregateUnits = readLe64(bytes.data() + 8);
    if ((version != 1 && version != 2) || blockSize < 512 || blockSize > 4096 ||
        (blockSize & (blockSize - 1)) != 0 || blockShift < 9 || blockShift > 12 ||
        (std::uint32_t(1) << blockShift) != blockSize || !aggregateUnits)
        return false;

    std::uint32_t aggregateUnitSize = 512;
    if (physicalBlockSize >= 512 && physicalBlockSize <= 4096 &&
        (physicalBlockSize & (physicalBlockSize - 1)) == 0 &&
        physicalBlockShift >= 9 && physicalBlockShift <= 12 &&
        (std::uint32_t(1) << physicalBlockShift) == physicalBlockSize)
        aggregateUnitSize = physicalBlockSize;
    if (aggregateUnits > std::uint64_t((std::numeric_limits<std::int64_t>::max)()) /
            aggregateUnitSize)
        return false;
    const std::uint64_t aggregateBytes = aggregateUnits * aggregateUnitSize;
    if (aggregateBytes > std::uint64_t(volumeSize)) return false;

    if (info) {
        info->version = version;
        info->blockSize = blockSize;
        info->flags = readLe32(bytes.data() + 36);
        info->state = readLe32(bytes.data() + 40);
        info->aggregateBytes = aggregateBytes;
        info->os2CaseInsensitive = (info->flags & kJfsOs2Flag) != 0;
    }
    return true;
}

bool readSuperblock(const peare_jfs_io& io, std::int64_t offset,
                    std::array<std::uint8_t, 184>* bytes) {
    return bytes && io.read && offset >= 0 && offset <= io.size &&
        std::int64_t(bytes->size()) <= io.size - offset &&
        io.read(io.context, offset, bytes->data(), std::int64_t(bytes->size()));
}

}  // namespace

struct JfsVolumeUpdate::State {
    peare_jfs_io io = {};
    JfsVolumeInfo info;
    std::uint64_t secondaryAitBlock = 0;
    std::vector<JfsExtent> inodeMap;
    std::vector<JfsExtent> blockMap;
    JfsBlockMapInfo blockMapInfo;
    JfsInodeMapInfo inodeMapInfo;
};

JfsVolumeUpdate::JfsVolumeUpdate() = default;
JfsVolumeUpdate::~JfsVolumeUpdate() = default;

bool JfsVolumeUpdate::probe(const peare_jfs_io& io, JfsVolumeInfo* info,
                            QString* error) {
    if (info) *info = JfsVolumeInfo();
    if (!io.context || !io.read || io.size < kSecondarySuperOffset + 184) {
        if (error) *error = QStringLiteral("The JFS volume range is invalid.");
        return false;
    }

    std::array<std::uint8_t, 184> primary = {};
    std::array<std::uint8_t, 184> secondary = {};
    JfsVolumeInfo primaryInfo;
    JfsVolumeInfo secondaryInfo;
    const bool primaryValid = readSuperblock(io, kPrimarySuperOffset, &primary) &&
        parseSuperblock(primary, io.size, &primaryInfo);
    const bool secondaryValid = readSuperblock(io, kSecondarySuperOffset, &secondary) &&
        parseSuperblock(secondary, io.size, &secondaryInfo);
    if (!primaryValid && !secondaryValid) {
        if (error) *error = QStringLiteral("No valid JFS superblock was found.");
        return false;
    }
    if (primaryValid && secondaryValid &&
        (primaryInfo.version != secondaryInfo.version ||
         primaryInfo.blockSize != secondaryInfo.blockSize ||
         primaryInfo.aggregateBytes != secondaryInfo.aggregateBytes ||
         primaryInfo.flags != secondaryInfo.flags)) {
        if (error) *error = QStringLiteral("The JFS superblock copies disagree.");
        return false;
    }
    if (info) *info = primaryValid ? primaryInfo : secondaryInfo;
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::formatEmpty(const peare_jfs_io& io, QString* error) {
    const std::uint32_t blockSize = 4096;
    const std::uint64_t totalBlocks = std::uint64_t(io.size) / blockSize;
    if (!io.context || !io.write || !io.flush || io.size % blockSize ||
        totalBlocks < 8192) {
        if (error) *error = QStringLiteral(
            "JFS creation requires a writable volume of at least 32 MiB.");
        return false;
    }

    const std::uint32_t fsckBlocks = 52;
    const std::uint32_t logBlocks = static_cast<std::uint32_t>(
        qMin<std::uint64_t>(32768, ((totalBlocks / 256 + 255) / 256) * 256));
    if (totalBlocks <= std::uint64_t(fsckBlocks) + logBlocks + 64) {
        if (error) *error = QStringLiteral("The JFS volume is too small for its metadata and log.");
        return false;
    }
    const std::uint64_t blockCount = totalBlocks - fsckBlocks - logBlocks;
    const std::uint64_t fsckStart = totalBlocks - fsckBlocks;
    const std::uint64_t logStart = blockCount;
    const std::uint32_t mapPages = static_cast<std::uint32_t>(
        (blockCount + kBlocksPerDmap - 1) / kBlocksPerDmap + 1 + 4);
    const std::uint64_t mapStart = 16;
    const std::uint64_t secondaryAim = mapStart + mapPages;
    const std::uint64_t secondaryAit = secondaryAim + 2;
    const std::uint64_t filesetAit = secondaryAit + 4;
    const std::uint64_t filesetAim = filesetAit + 4;
    const std::uint64_t filesetInodeExtent = filesetAim + 2;
    if (filesetInodeExtent + 4 >= blockCount) {
        if (error) *error = QStringLiteral("The JFS volume cannot hold its initial metadata.");
        return false;
    }

    std::vector<std::uint8_t> allocated(std::size_t(blockCount), 0);
    const auto reserve = [&allocated, blockCount](std::uint64_t first,
                                                   std::uint64_t count) {
        if (first > blockCount || count > blockCount - first) return false;
        std::fill(allocated.begin() + std::size_t(first),
                  allocated.begin() + std::size_t(first + count), 1);
        return true;
    };
    if (!reserve(0, 8) || !reserve(8, 1) || !reserve(9, 2) ||
        !reserve(11, 4) || !reserve(15, 1) || !reserve(mapStart, mapPages) ||
        !reserve(secondaryAim, 2) || !reserve(secondaryAit, 4) ||
        !reserve(filesetAit, 4) || !reserve(filesetAim, 2) ||
        !reserve(filesetInodeExtent, 4)) {
        if (error) *error = QStringLiteral("The JFS metadata layout overlaps or exceeds the volume.");
        return false;
    }

    std::uint64_t freeBlocks = 0;
    std::vector<std::uint64_t> groupFree(128, 0);
    const std::uint32_t groupCount = static_cast<std::uint32_t>(
        (blockCount + kBlocksPerDmap - 1) / kBlocksPerDmap);
    for (std::uint64_t block = 0; block < blockCount; ++block) {
        if (!allocated[std::size_t(block)]) {
            ++freeBlocks;
            ++groupFree[std::size_t(block / kBlocksPerDmap)];
        }
    }

    std::array<std::uint8_t, kDmapPageBytes> page = {};
    std::vector<std::int8_t> dmapRoots;
    const std::uint64_t dmapCount =
        (blockCount + kBlocksPerDmap - 1) / kBlocksPerDmap;
    dmapRoots.reserve(std::size_t(dmapCount));
    for (std::uint64_t index = 0; index < dmapCount; ++index) {
        page.fill(0);
        const std::uint64_t first = index * kBlocksPerDmap;
        const std::uint32_t count = static_cast<std::uint32_t>(qMin<std::uint64_t>(
            kBlocksPerDmap, blockCount - first));
        std::uint32_t pageFree = 0;
        for (std::uint32_t bit = 0; bit < count; ++bit) {
            if (allocated[std::size_t(first + bit)]) {
                const std::size_t wordOffset = kDmapWorkingMapOffset +
                    std::size_t(bit / 32) * 4;
                const std::uint32_t mask = 0x80000000U >> (bit % 32);
                writeLe32(page.data() + wordOffset,
                          readLe32(page.data() + wordOffset) | mask);
                writeLe32(page.data() + 3072 + std::size_t(bit / 32) * 4,
                          readLe32(page.data() + 3072 + std::size_t(bit / 32) * 4) | mask);
            } else {
                ++pageFree;
            }
        }
        writeLe32(page.data(), count);
        writeLe32(page.data() + 4, pageFree);
        writeLe64(page.data() + 8, first);
        writeLe32(page.data() + kDmapTreeOffset, 256);
        writeLe32(page.data() + kDmapTreeOffset + 4, 8);
        writeLe32(page.data() + kDmapTreeOffset + 8, kDmapTreeLeafIndex);
        writeLe32(page.data() + kDmapTreeOffset + 12, 4);
        page[kDmapTreeOffset + 16] = 5;
        if (!rebuildDmapSummaryTree(&page)) {
            if (error) *error = QStringLiteral("Cannot initialize a JFS allocation summary.");
            return false;
        }
        dmapRoots.push_back(static_cast<std::int8_t>(page[kDmapTreeLeavesOffset]));
        const std::uint64_t logicalPage = dmapLogicalPage(index, 1);
        if (!io.write(io.context, static_cast<std::int64_t>(
                (mapStart + logicalPage) * blockSize), page.data(), page.size())) {
            if (error) *error = QStringLiteral("Cannot write a JFS allocation page.");
            return false;
        }
    }

    std::array<std::uint8_t, kDmapPageBytes> controlTree = {};
    std::int8_t controlRoot = -1;
    if (!makeControlPage(dmapRoots, 0, &controlTree, &controlRoot) ||
        !io.write(io.context, static_cast<std::int64_t>((mapStart + 3) * blockSize),
                  controlTree.data(), controlTree.size())) {
        if (error) *error = QStringLiteral("Cannot write the JFS allocation control page.");
        return false;
    }

    std::array<std::uint8_t, 4096> blockMapHeader = {};
    writeLe64(blockMapHeader.data(), blockCount);
    writeLe64(blockMapHeader.data() + 8, freeBlocks);
    writeLe32(blockMapHeader.data() + 16, 0);
    writeLe32(blockMapHeader.data() + 20, groupCount);
    writeLe32(blockMapHeader.data() + 24, 0);
    writeLe32(blockMapHeader.data() + 28, 0);
    writeLe32(blockMapHeader.data() + 32, 0);
    writeLe32(blockMapHeader.data() + 36, 0);
    writeLe32(blockMapHeader.data() + 40, 0);
    writeLe32(blockMapHeader.data() + 44, 1);
    writeLe32(blockMapHeader.data() + 48, 341);
    writeLe32(blockMapHeader.data() + 52, 13);
    for (std::uint32_t group = 0; group < groupCount; ++group)
        writeLe64(blockMapHeader.data() + 56 + std::size_t(group) * 8,
                  groupFree[group]);
    writeLe64(blockMapHeader.data() + 1080, kBlocksPerDmap);
    if (!io.write(io.context, static_cast<std::int64_t>(mapStart * blockSize),
                  blockMapHeader.data(), blockMapHeader.size())) {
        if (error) *error = QStringLiteral("Cannot write the JFS block-map header.");
        return false;
    }

    const std::uint32_t stamp = static_cast<std::uint32_t>(std::time(nullptr));
    std::array<std::uint8_t, 8192> aggregateMap = {};
    initializeInodeMap(&aggregateMap, 11, kBlocksPerDmap, 5);
    if (!io.write(io.context, 9 * blockSize, aggregateMap.data(), aggregateMap.size())) {
        if (error) *error = QStringLiteral("Cannot write the aggregate JFS inode map.");
        return false;
    }
    std::array<std::uint8_t, 16384> aggregateAit = {};
    initializeExtentInode(aggregateAit.data() + kInodeSize, stamp, 1, 1,
        11, 8192, 2, 0x00018000U, 9, 2);
    initializeExtentInode(aggregateAit.data() + 2 * kInodeSize, stamp, 1, 2,
        11, std::uint64_t(mapPages) * blockSize, mapPages, 0x00018000U,
        mapStart, mapPages);
    initializeExtentInode(aggregateAit.data() + 3 * kInodeSize, stamp, 1, 3,
        11, 0, 0, 0x00018000U, 0, 0);
    initializeExtentInode(aggregateAit.data() + 4 * kInodeSize, stamp, 1, 4,
        11, 0, 0, 0x00038000U, 0, 0);
    initializeExtentInode(aggregateAit.data() + 16 * kInodeSize, stamp, 1, 16,
        11, 8192, 2, 0x00018000U, 35, 2);
    if (!io.write(io.context, 11 * blockSize, aggregateAit.data(), aggregateAit.size())) {
        if (error) *error = QStringLiteral("Cannot write the aggregate JFS inode table.");
        return false;
    }
    std::array<std::uint8_t, 8192> secondaryMap = {};
    initializeInodeMap(&secondaryMap, secondaryAit, kBlocksPerDmap, 5);
    std::array<std::uint8_t, 16384> secondaryAitBytes = aggregateAit;
    for (std::uint32_t inode = 1; inode < 32; ++inode) {
        std::uint8_t* entry = secondaryAitBytes.data() +
            std::size_t(inode) * kInodeSize;
        if (readLe32(entry + 40)) writePxd(entry + 16, secondaryAit, 4);
    }
    if (!io.write(io.context, static_cast<std::int64_t>(secondaryAim * blockSize),
                  secondaryMap.data(), secondaryMap.size()) ||
        !io.write(io.context, static_cast<std::int64_t>(secondaryAit * blockSize),
                  secondaryAitBytes.data(), secondaryAitBytes.size())) {
        if (error) *error = QStringLiteral("Cannot write the secondary JFS inode structures.");
        return false;
    }

    std::array<std::uint8_t, 16384> filesetInodes = {};
    initializeExtentInode(filesetInodes.data(), stamp, 16, 0, filesetAit,
        0, 0, 0x00018000U, 0, 0);
    initializeExtentInode(filesetInodes.data() + kInodeSize, stamp, 16, 1,
        filesetAit, 0, 0, 0x00018000U, 0, 0);
    std::uint8_t* root = filesetInodes.data() + 2 * kInodeSize;
    initializeExtentInode(root, stamp, 16, 2, filesetAit, 384, 0,
        0x200041EDU, 0, 0);
    root[40] = 2;
    std::uint8_t* directory = root + 224;
    directory[16] = kDxdIndex | kBtRoot | kBtLeaf;
    directory[17] = 0;
    directory[18] = 8;
    directory[19] = 1;
    writeLe32(directory + 20, 2);
    for (std::uint32_t slot = 1; slot < 9; ++slot) {
        directory[32 + slot * 32] = static_cast<std::uint8_t>(
            slot < 8 ? slot + 1 : 0xFF);
        directory[33 + slot * 32] = 1;
    }
    initializeExtentInode(filesetInodes.data() + 3 * kInodeSize, stamp, 16, 3,
        filesetAit, 0, 0, 0x00018000U, 0, 0);
    if (!io.write(io.context, static_cast<std::int64_t>(filesetAit * blockSize),
                  filesetInodes.data(), filesetInodes.size())) {
        if (error) *error = QStringLiteral("Cannot write the initial JFS fileset.");
        return false;
    }
    std::array<std::uint8_t, 8192> filesetMap = {};
    initializeInodeMap(&filesetMap, filesetAit, kBlocksPerDmap, 4);
    std::uint8_t* filesetControl = filesetMap.data();
    std::uint8_t* filesetIag = filesetMap.data() + kIagSize;
    const std::uint64_t filesetAg = filesetAit / kBlocksPerDmap;
    writeLe32(filesetControl + 8, 64);
    writeLe32(filesetControl + 12, 32);
    writeLe32(filesetIag + 32, 0xBFFFFFFFU);
    writeLe32(filesetIag + 48, 0xC0000000U);
    writeLe32(filesetIag + 64, 32);
    writeLe32(filesetIag + 68, 126);
    writeLe32(filesetIag + 2048, 0xFFFFFFFFU);
    writeLe32(filesetIag + 2560, 0xFFFFFFFFU);
    writePxd(filesetIag + kIagInodeExtentOffset + 8,
             filesetInodeExtent, 4);
    std::uint8_t* filesetAgEntry = filesetControl + 2048 +
        std::size_t(filesetAg) * 16;
    writeLe32(filesetAgEntry + 8, 64);
    writeLe32(filesetAgEntry + 12, 32);
    if (!io.write(io.context, static_cast<std::int64_t>(filesetAim * blockSize),
                  filesetMap.data(), filesetMap.size())) {
        if (error) *error = QStringLiteral("Cannot write the JFS fileset inode map.");
        return false;
    }
    std::array<std::uint8_t, 16384> filesetInodeBytes = {};
    if (!io.write(io.context,
            static_cast<std::int64_t>(filesetInodeExtent * blockSize),
            filesetInodeBytes.data(), filesetInodeBytes.size())) {
        if (error) *error = QStringLiteral("Cannot initialize the JFS fileset inode extent.");
        return false;
    }

    std::array<std::uint8_t, 4096> logSuper = {};
    writeLe32(logSuper.data(), 0x87654321U);
    writeLe32(logSuper.data() + 4, 1);
    writeLe32(logSuper.data() + 12, logBlocks);
    writeLe32(logSuper.data() + 16, blockSize);
    writeLe32(logSuper.data() + 20, 12);
    writeLe32(logSuper.data() + 24, 0x40000900U);
    writeLe32(logSuper.data() + 28, 1);
    writeLe32(logSuper.data() + 32, 2 * 4096 + 40);
    if (!io.write(io.context, static_cast<std::int64_t>((logStart + 1) * blockSize),
                  logSuper.data(), logSuper.size())) {
        if (error) *error = QStringLiteral("Cannot initialize the inline JFS log.");
        return false;
    }
    for (std::uint32_t index = 2; index < logBlocks; ++index) {
        std::array<std::uint8_t, 4096> logPage = {};
        writeLe32(logPage.data(), index - 2);
        writeLe16(logPage.data() + 6, 8);
        writeLe32(logPage.data() + 4088, index - 2);
        writeLe16(logPage.data() + 4094, 8);
        if (!io.write(io.context,
                static_cast<std::int64_t>((logStart + index) * blockSize),
                logPage.data(), logPage.size())) {
            if (error) *error = QStringLiteral("Cannot initialize an inline JFS log page.");
            return false;
        }
    }

    std::array<std::uint8_t, 4096> super = {};
    std::memcpy(super.data(), "JFS1", 4);
    writeLe32(super.data() + 4, 1);
    writeLe64(super.data() + 8, blockCount * 8);
    writeLe32(super.data() + 16, blockSize);
    writeLe16(super.data() + 20, 12);
    writeLe16(super.data() + 22, 3);
    writeLe32(super.data() + 24, 512);
    writeLe16(super.data() + 28, 9);
    writeLe32(super.data() + 32, kBlocksPerDmap);
    writeLe32(super.data() + 36, 0x40000900U);
    writePxd(super.data() + 48, secondaryAit, 4);
    writePxd(super.data() + 56, secondaryAim, 2);
    writePxd(super.data() + 72, logStart, logBlocks);
    writePxd(super.data() + 80, fsckStart, fsckBlocks);
    writeLe32(super.data() + 88, stamp);
    writeLe32(super.data() + 96, 50);
    std::memcpy(super.data() + 101, "PEARE", 5);
    const QByteArray uuid = QUuid::createUuid().toRfc4122();
    if (uuid.size() == 16) std::memcpy(super.data() + 136, uuid.constData(), 16);
    std::memcpy(super.data() + 152, "PEARE", 5);
    if (!io.write(io.context, kPrimarySuperOffset, super.data(), super.size()) ||
        !io.write(io.context, kSecondarySuperOffset, super.data(), super.size()) ||
        !io.flush(io.context)) {
        if (error) *error = QStringLiteral("Cannot publish the JFS superblocks.");
        return false;
    }
    JfsVolumeInfo info;
    return probe(io, &info, error) && info.version == 1 &&
        info.blockSize == blockSize && info.os2CaseInsensitive;
}

bool JfsVolumeUpdate::begin(const peare_jfs_io& io, QString* error) {
    abort();
    JfsVolumeInfo info;
    if (!probe(io, &info, error)) return false;
    std::array<std::uint8_t, 184> primary = {};
    std::array<std::uint8_t, 184> secondary = {};
    readSuperblock(io, kPrimarySuperOffset, &primary);
    readSuperblock(io, kSecondarySuperOffset, &secondary);
    const std::uint8_t* superblock =
        std::memcmp(primary.data(), "JFS1", 4) == 0 ? primary.data() : secondary.data();
    const std::uint64_t secondaryAitBlock = pxdAddress(superblock + 48);
    std::unique_ptr<State> state(new State);
    state->io = io;
    state->info = info;
    state->secondaryAitBlock = secondaryAitBlock;
    const JfsInode blockMapInode = readAggregateInode(
        io, 0, kBlockMapInode);
    state->blockMap = inodeExtents(io, info.blockSize, blockMapInode);
    std::array<std::uint8_t, 1088> blockMapHeader = {};
    if (state->blockMap.empty() ||
        !readMappedBytes(io, info.blockSize, state->blockMap, 0,
                         blockMapHeader.data(), blockMapHeader.size())) {
        if (error) *error = QStringLiteral("The JFS block allocation map is invalid.");
        return false;
    }
    state->blockMapInfo.blockCount = readLe64(blockMapHeader.data());
    state->blockMapInfo.freeBlocks = readLe64(blockMapHeader.data() + 8);
    const std::uint32_t logBlocksPerPage = readLe32(blockMapHeader.data() + 16);
    state->blockMapInfo.allocationGroupCount =
        readLe32(blockMapHeader.data() + 20);
    state->blockMapInfo.allocationGroupSize = readLe64(
        blockMapHeader.data() + 1080);
    const std::uint32_t maxAllocationGroup =
        readLe32(blockMapHeader.data() + 28);
    if (state->blockMapInfo.allocationGroupCount > 128 || maxAllocationGroup > 127) {
        if (error) *error = QStringLiteral("The JFS allocation-group header is invalid.");
        return false;
    }
    if (!state->blockMapInfo.allocationGroupSize ||
        state->blockMapInfo.allocationGroupSize % kBlocksPerDmap) {
        if (error) *error = QStringLiteral("The JFS allocation-group size is invalid.");
        return false;
    }
    state->blockMapInfo.allocationGroupFreeCounts.resize(
        state->blockMapInfo.allocationGroupCount);
    for (std::uint32_t index = 0;
         index < state->blockMapInfo.allocationGroupCount; ++index) {
        const std::uint64_t groupFree = readLe64(
            blockMapHeader.data() + 56 + std::size_t(index) * 8);
        state->blockMapInfo.allocationGroupFreeCounts[index] = groupFree;
        if (groupFree > state->blockMapInfo.blockCount -
                state->blockMapInfo.allocationGroupFreeBlocks) {
            if (error) *error = QStringLiteral(
                "The JFS allocation-group free-block counters overflow the volume.");
            return false;
        }
        state->blockMapInfo.allocationGroupFreeBlocks += groupFree;
        if (groupFree) state->blockMapInfo.highestActiveAllocationGroup = index;
    }
    if (logBlocksPerPage > 3 || !state->blockMapInfo.blockCount ||
        state->blockMapInfo.freeBlocks > state->blockMapInfo.blockCount ||
        (state->blockMapInfo.blockCount != info.aggregateBytes / info.blockSize) ||
        (std::uint32_t(1) << logBlocksPerPage) != 4096U / info.blockSize) {
        if (error) *error = QStringLiteral("The JFS block allocation map header is inconsistent.");
        return false;
    }
    state->blockMapInfo.blocksPerPage = std::uint32_t(1) << logBlocksPerPage;
    if (!validateDmapPages(io, info.blockSize, state->blockMap,
                           &state->blockMapInfo, error)) {
        return false;
    }
    if (!validateDmapControlTrees(io, info.blockSize, state->blockMap,
                                  &state->blockMapInfo)) {
        if (error) *error = QStringLiteral(
            "The JFS block-map control tree is invalid or unreadable.");
        return false;
    }
    if (!loadFilesetRoot(io, info, 0, &state->inodeMap) &&
        (!secondaryAitBlock || !loadFilesetRoot(io, info,
                                                secondaryAitBlock * info.blockSize,
                                                &state->inodeMap))) {
        if (error) *error = QStringLiteral("The JFS fileset inode map or root inode is invalid.");
        return false;
    }
    const JfsInode imapInode = readAggregateInode(io, 0, kInodeMapInode);
    std::array<std::uint8_t, kIagSize> imapControl = {};
    if (!imapInode.valid ||
        !readMappedBytes(io, info.blockSize, state->inodeMap, 0,
                         imapControl.data(), imapControl.size())) {
        if (error) *error = QStringLiteral("The JFS inode map control page is invalid.");
        return false;
    }
    state->inodeMapInfo.reportedBackedInodes = readLe32(imapControl.data() + 8);
    state->inodeMapInfo.reportedFreeInodes = readLe32(imapControl.data() + 12);
    state->inodeMapInfo.iagCount = readLe32(imapControl.data() + 4);
    if (state->inodeMapInfo.iagCount > (1U << 20) ||
        state->inodeMapInfo.reportedFreeInodes >
            state->inodeMapInfo.reportedBackedInodes) {
        if (error) *error = QStringLiteral("The JFS inode map control counters are invalid.");
        return false;
    }
    std::array<std::uint8_t, kIagSize> iag = {};
    for (std::uint64_t iagNumber = 0;
         iagNumber < state->inodeMapInfo.iagCount; ++iagNumber) {
        if (!readMappedBytes(io, info.blockSize, state->inodeMap,
                             (iagNumber + 1) * kIagSize, iag.data(), iag.size()) ||
            readLe32(iag.data() + 8) != iagNumber) {
            if (error) *error = QStringLiteral("JFS inode allocation group %1 is invalid.")
                .arg(qulonglong(iagNumber));
            return false;
        }
        std::uint64_t workingFree = 0;
        std::uint64_t persistentFree = 0;
        for (std::uint32_t inodeIndex = 0; inodeIndex < kInodesPerIag;
             ++inodeIndex) {
            const std::uint32_t extentIndex = inodeIndex / kInodesPerExtent;
            const std::uint8_t* extent = iag.data() + kIagInodeExtentOffset +
                std::size_t(extentIndex) * 8;
            if (!pxdAddress(extent) || !pxdLength(extent)) continue;
            const std::uint32_t wordIndex = inodeIndex / 32;
            const std::uint32_t bitIndex = inodeIndex % 32;
            const std::uint32_t mask = 0x80000000U >> bitIndex;
            const std::uint32_t working = readLe32(
                iag.data() + 2048 + std::size_t(wordIndex) * 4);
            const std::uint32_t persistent = readLe32(
                iag.data() + 2560 + std::size_t(wordIndex) * 4);
            if (!(working & mask)) ++workingFree;
            if (!(persistent & mask)) ++persistentFree;
        }
        if (workingFree != readLe32(iag.data() + 64)) {
            if (error) *error = QStringLiteral(
                "JFS IAG %1 working bitmap and free-inode counter disagree.")
                .arg(qulonglong(iagNumber));
            return false;
        }
        state->inodeMapInfo.verifiedFreeInodes += workingFree;
        state->inodeMapInfo.verifiedPersistentFreeInodes += persistentFree;
    }
    state_ = std::move(state);
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::changeBlocks(std::uint64_t startBlock,
                                   std::uint32_t blockCount, bool allocate,
                                   QString* error) {
    if (!state_ || !blockCount || !state_->io.write || !state_->io.flush) {
        if (error) *error = QStringLiteral(
            "The JFS update is inactive or the write callbacks are unavailable.");
        return false;
    }
    if (state_->info.state != kJfsCleanState) {
        if (error) *error = QStringLiteral(
            "JFS mutations require an unmounted, clean volume.");
        return false;
    }
    const JfsBlockMapInfo& current = state_->blockMapInfo;
    if (current.allocationGroupBitmapMismatches ||
        current.verifiedFreeBlocks != current.freeBlocks ||
        current.allocationGroupFreeBlocks != current.freeBlocks) {
        if (error) *error = QStringLiteral(
            "The JFS block allocation maps and counters are inconsistent "
            "(summary=%1, groups=%2, bitmap-free=%3, header-free=%4, "
            "group-free=%5).")
            .arg(qulonglong(current.dmapSummaryTreeMismatches))
            .arg(qulonglong(current.allocationGroupBitmapMismatches))
            .arg(qulonglong(current.verifiedFreeBlocks))
            .arg(qulonglong(current.freeBlocks))
            .arg(qulonglong(current.allocationGroupFreeBlocks));
        return false;
    }
    if (startBlock > current.blockCount ||
        blockCount > current.blockCount - startBlock) {
        if (error) *error = QStringLiteral("The JFS block range is outside the volume.");
        return false;
    }

    const std::uint64_t dmapCount = current.verifiedDmapPages;
    std::vector<std::array<std::uint8_t, kDmapPageBytes> > pages(
        static_cast<std::size_t>(dmapCount),
        std::array<std::uint8_t, kDmapPageBytes>());
    std::vector<std::uint64_t> groupFree = current.allocationGroupFreeCounts;
    std::array<std::uint8_t, 1088> header = {};
    if (!readMappedBytes(state_->io, state_->info.blockSize, state_->blockMap,
                         0, header.data(), header.size())) {
        if (error) *error = QStringLiteral("Cannot read the JFS block-map header.");
        return false;
    }
    std::uint64_t diskFree = 0;
    std::set<std::uint64_t> changedPages;
    std::vector<std::uint64_t> diskGroupFree(groupFree.size(), 0);
    for (std::uint64_t index = 0; index < dmapCount; ++index) {
        const std::uint64_t logicalPage = dmapLogicalPage(
            index, current.blocksPerPage);
        if (!readMappedBytes(state_->io, state_->info.blockSize, state_->blockMap,
                             logicalPage * state_->info.blockSize,
                             pages[std::size_t(index)].data(), kDmapPageBytes)) {
            if (error) *error = QStringLiteral("Cannot read JFS dmap %1.")
                .arg(qulonglong(index));
            return false;
        }
        const std::array<std::uint8_t, kDmapPageBytes>& page =
            pages[std::size_t(index)];
        if (readLe32(page.data() + 4) > readLe32(page.data())) {
            if (error) *error = QStringLiteral("JFS dmap %1 is inconsistent.")
                .arg(qulonglong(index));
            return false;
        }
        if (!validateDmapSummaryTree(page)) {
            if (!rebuildDmapSummaryTree(&pages[std::size_t(index)])) {
                if (error) *error = QStringLiteral(
                    "Cannot rebuild the JFS dmap summary tree.");
                return false;
            }
            changedPages.insert(index);
        }
        std::uint64_t pageFree = 0;
        const std::uint32_t validBlocks = readLe32(page.data());
        for (std::uint32_t word = 0; word < 256; ++word) {
            const std::uint32_t working = readLe32(
                page.data() + kDmapWorkingMapOffset + word * 4);
            const std::uint32_t remaining = validBlocks > word * 32
                ? validBlocks - word * 32 : 0;
            const std::uint32_t validBits = qMin<std::uint32_t>(32, remaining);
            const std::uint32_t mask = validBits == 32 ? 0xFFFFFFFFU
                : (validBits ? 0xFFFFFFFFU << (32 - validBits) : 0U);
            pageFree += validBits - countSetBits(working & mask);
        }
        if (pageFree != readLe32(page.data() + 4) || pageFree > validBlocks) {
            if (error) *error = QStringLiteral("JFS dmap counters are inconsistent.");
            return false;
        }
        diskFree += pageFree;
        const std::uint64_t group = readLe64(page.data() + 8) /
            current.allocationGroupSize;
        if (group >= diskGroupFree.size()) {
            if (error) *error = QStringLiteral("A JFS dmap has an invalid group index.");
            return false;
        }
        diskGroupFree[std::size_t(group)] += pageFree;
    }
    if (diskFree != readLe64(header.data() + 8) || diskFree != current.freeBlocks) {
        if (error) *error = QStringLiteral(
            "The JFS global free-block count changed (bitmap=%1, header=%2, state=%3).")
            .arg(qulonglong(diskFree))
            .arg(qulonglong(readLe64(header.data() + 8)))
            .arg(qulonglong(current.freeBlocks));
        return false;
    }
    for (std::size_t group = 0; group < diskGroupFree.size(); ++group) {
        if (diskGroupFree[group] != groupFree[group] ||
            diskGroupFree[group] != readLe64(header.data() + 56 + group * 8)) {
            if (error) *error = QStringLiteral(
                "A JFS allocation-group free-block count changed or is inconsistent.");
            return false;
        }
    }

    for (std::uint32_t index = 0; index < blockCount; ++index) {
        const std::uint64_t block = startBlock + index;
        const std::uint64_t pageIndex = block / kBlocksPerDmap;
        const std::uint32_t bitInPage = std::uint32_t(block % kBlocksPerDmap);
        const std::uint32_t wordIndex = bitInPage / 32;
        const std::uint32_t mask = 0x80000000U >> (bitInPage % 32);
        std::array<std::uint8_t, kDmapPageBytes>& page = pages[std::size_t(pageIndex)];
        const std::uint32_t word = readLe32(
            page.data() + kDmapWorkingMapOffset + wordIndex * 4);
        const std::uint32_t persistentWord = readLe32(
            page.data() + 3072 + wordIndex * 4);
        const bool isAllocated = (word & mask) != 0;
        const bool isPersistentlyAllocated = (persistentWord & mask) != 0;
        if (isAllocated == allocate || isPersistentlyAllocated == allocate) {
            if (error) {
                *error = allocate
                    ? QStringLiteral("The requested JFS allocation is not free in both maps.")
                    : QStringLiteral("The requested JFS free range is not allocated in both maps.");
            }
            return false;
        }
        const std::uint32_t updated = allocate ? (word | mask) : (word & ~mask);
        writeLe32(page.data() + kDmapWorkingMapOffset + wordIndex * 4, updated);
        const std::uint32_t updatedPersistent = allocate
            ? (persistentWord | mask) : (persistentWord & ~mask);
        writeLe32(page.data() + 3072 + wordIndex * 4, updatedPersistent);
        const std::uint32_t freeCount = readLe32(page.data() + 4);
        if ((allocate && !freeCount) ||
            (!allocate && freeCount >= readLe32(page.data()))) {
            if (error) *error = QStringLiteral("A JFS dmap free counter would overflow.");
            return false;
        }
        writeLe32(page.data() + 4, allocate ? freeCount - 1 : freeCount + 1);
        const std::uint64_t group = block / current.allocationGroupSize;
        if (group >= groupFree.size()) {
            if (error) *error = QStringLiteral("The JFS allocation group is invalid.");
            return false;
        }
        if (allocate) --groupFree[std::size_t(group)];
        else ++groupFree[std::size_t(group)];
    }
    const std::uint64_t firstChangedPage = startBlock / kBlocksPerDmap;
    const std::uint64_t lastChangedPage =
        (startBlock + blockCount - 1) / kBlocksPerDmap;
    for (std::uint64_t page = firstChangedPage; page <= lastChangedPage; ++page)
        changedPages.insert(page);
    for (std::set<std::uint64_t>::const_iterator it = changedPages.begin();
         it != changedPages.end(); ++it) {
        if (!rebuildDmapSummaryTree(&pages[std::size_t(*it)])) {
            if (error) *error = QStringLiteral("Cannot rebuild a JFS dmap summary tree.");
            return false;
        }
    }
    const std::uint64_t newFree = allocate
        ? current.freeBlocks - blockCount : current.freeBlocks + blockCount;
    if ((!allocate && blockCount > current.blockCount - current.freeBlocks) ||
        (allocate && blockCount > current.verifiedPersistentFreeBlocks)) {
        if (error) *error = QStringLiteral("The JFS free-block counters would overflow.");
        return false;
    }
    const std::uint64_t newPersistentFree = allocate
        ? current.verifiedPersistentFreeBlocks - blockCount
        : current.verifiedPersistentFreeBlocks + blockCount;
    writeLe64(header.data() + 8, newFree);
    std::uint32_t highest = 0;
    for (std::size_t index = 0; index < groupFree.size(); ++index) {
        writeLe64(header.data() + 56 + index * 8, groupFree[index]);
        if (groupFree[index]) highest = std::uint32_t(index);
    }
    writeLe32(header.data() + 28, highest);

    std::vector<std::array<std::uint8_t, kDmapPageBytes> > controls;
    std::vector<std::uint64_t> controlOffsets;
    const std::uint64_t l0Count = (dmapCount + 1023) / 1024;
    const std::uint64_t l1Count = (l0Count + 1023) / 1024;
    const std::uint64_t l2Count = (l1Count + 1023) / 1024;
    std::vector<std::int8_t> childRoots;
    childRoots.reserve(std::size_t(dmapCount));
    for (std::size_t i = 0; i < pages.size(); ++i)
        childRoots.push_back(static_cast<std::int8_t>(
            pages[i][kDmapTreeLeavesOffset]));
    for (std::uint32_t level = 0; level < 3; ++level) {
        const std::uint64_t count = level == 0 ? l0Count
            : level == 1 ? (l0Count > 1 ? l1Count : 0)
                         : (l1Count > 1 ? l2Count : 0);
        std::vector<std::int8_t> roots;
        roots.reserve(std::size_t(count));
        for (std::uint64_t pageIndex = 0; pageIndex < count; ++pageIndex) {
            std::vector<std::int8_t> leaves(1024, -1);
            const std::uint64_t first = pageIndex * 1024;
            const std::uint64_t n = qMin<std::uint64_t>(1024,
                childRoots.size() - first);
            for (std::uint64_t i = 0; i < n; ++i)
                leaves[std::size_t(i)] = childRoots[std::size_t(first + i)];
            std::array<std::uint8_t, kDmapPageBytes> control = {};
            std::int8_t root = -1;
            if (!makeControlPage(leaves, level, &control, &root)) return false;
            controls.push_back(control);
            controlOffsets.push_back(controlLogicalPage(level, pageIndex,
                current.blocksPerPage) * state_->info.blockSize);
            roots.push_back(root);
        }
        childRoots.swap(roots);
    }

    for (std::set<std::uint64_t>::const_iterator it = changedPages.begin();
         it != changedPages.end(); ++it) {
        const std::size_t i = std::size_t(*it);
        if (!writeMappedBytes(state_->io, state_->info.blockSize,
                state_->blockMap,
                dmapLogicalPage(i, current.blocksPerPage) * state_->info.blockSize,
                pages[i].data(), pages[i].size())) {
            if (error) *error = QStringLiteral("Cannot write a JFS dmap page.");
            return false;
        }
    }
    for (std::size_t i = 0; i < controls.size(); ++i) {
        if (!writeMappedBytes(state_->io, state_->info.blockSize, state_->blockMap,
                controlOffsets[i], controls[i].data(), kDmapControlTreeBytes)) {
            if (error) *error = QStringLiteral("Cannot write a JFS control tree.");
            return false;
        }
    }
    if (!writeMappedBytes(state_->io, state_->info.blockSize, state_->blockMap,
                         0, header.data(), header.size()) ||
        !state_->io.flush(state_->io.context)) {
        if (error) *error = QStringLiteral("Cannot flush the JFS block allocation map.");
        return false;
    }
    state_->blockMapInfo.freeBlocks = newFree;
    state_->blockMapInfo.verifiedFreeBlocks = newFree;
    state_->blockMapInfo.verifiedPersistentFreeBlocks = newPersistentFree;
    state_->blockMapInfo.allocationGroupFreeCounts = groupFree;
    state_->blockMapInfo.verifiedAllocationGroupFreeCounts = groupFree;
    state_->blockMapInfo.allocationGroupFreeBlocks = newFree;
    state_->blockMapInfo.highestActiveAllocationGroup = highest;
    state_->blockMapInfo.dmapSummaryTreeMismatches = 0;
    state_->blockMapInfo.firstDmapSummaryMismatchPage = 0;
    state_->blockMapInfo.firstDmapSummaryMismatchNode = 0;
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::allocateBlocks(std::uint32_t blockCount,
                                     JfsBlockRange* range, QString* error) {
    if (range) *range = JfsBlockRange();
    if (!state_ || !range || !blockCount) {
        if (error) *error = QStringLiteral("The JFS allocation request is invalid.");
        return false;
    }
    if (state_->info.state != kJfsCleanState) {
        if (error) *error = QStringLiteral(
            "JFS mutations require an unmounted, clean volume.");
        return false;
    }
    const JfsBlockMapInfo& info = state_->blockMapInfo;
    if (info.allocationGroupBitmapMismatches ||
        info.verifiedFreeBlocks != info.freeBlocks ||
        info.allocationGroupFreeBlocks != info.freeBlocks ||
        blockCount > info.freeBlocks) {
        if (error) *error = QStringLiteral(
            "The JFS block allocation maps and counters are inconsistent or full "
            "(summary=%1, groups=%2, bitmap-free=%3, header-free=%4, "
            "group-free=%5, requested=%6).")
            .arg(qulonglong(info.dmapSummaryTreeMismatches))
            .arg(qulonglong(info.allocationGroupBitmapMismatches))
            .arg(qulonglong(info.verifiedFreeBlocks))
            .arg(qulonglong(info.freeBlocks))
            .arg(qulonglong(info.allocationGroupFreeBlocks))
            .arg(qulonglong(blockCount))
            .append(QStringLiteral("; first summary mismatch page=%1 node=%2")
                .arg(qulonglong(info.firstDmapSummaryMismatchPage))
                .arg(info.firstDmapSummaryMismatchNode)
                .append(QStringLiteral(" actual=%1 expected=%2")
                    .arg(info.firstDmapSummaryMismatchActual)
                    .arg(info.firstDmapSummaryMismatchExpected)));
        return false;
    }
    std::uint64_t runStart = 0;
    std::uint32_t runLength = 0;
    const auto overlapsReservedMetadata = [this](std::uint64_t block) {
        const std::uint64_t blockStart = block * state_->info.blockSize;
        const std::uint64_t blockEnd = blockStart + state_->info.blockSize;
        const std::uint64_t superOffsets[] = {
            std::uint64_t(kPrimarySuperOffset),
            std::uint64_t(kSecondarySuperOffset)
        };
        for (std::uint64_t superOffset : superOffsets) {
            if (blockStart < superOffset + 184 && superOffset < blockEnd)
                return true;
        }
        const std::vector<JfsExtent>* maps[] = {
            &state_->blockMap, &state_->inodeMap
        };
        for (const std::vector<JfsExtent>* map : maps) {
            for (const JfsExtent& extent : *map) {
                if (block >= extent.physicalBlock &&
                    block - extent.physicalBlock < extent.blockCount)
                    return true;
            }
        }
        return false;
    };
    for (std::uint64_t pageIndex = 0; pageIndex < info.verifiedDmapPages; ++pageIndex) {
        std::array<std::uint8_t, kDmapPageBytes> page = {};
        if (!readMappedBytes(state_->io, state_->info.blockSize,
                state_->blockMap,
                dmapLogicalPage(pageIndex, info.blocksPerPage) *
                    state_->info.blockSize,
                page.data(), page.size())) {
            if (error) *error = QStringLiteral("Cannot read the JFS block map.");
            return false;
        }
        const std::uint32_t validBlocks = readLe32(page.data());
        for (std::uint32_t bit = 0; bit < validBlocks; ++bit) {
            const std::uint32_t word = readLe32(page.data() +
                kDmapWorkingMapOffset + (bit / 32) * 4);
            const std::uint32_t persistentWord = readLe32(page.data() +
                3072 + (bit / 32) * 4);
            const std::uint32_t mask = 0x80000000U >> (bit % 32);
            const bool free = !(word & mask) && !(persistentWord & mask);
            const std::uint64_t block = pageIndex * kBlocksPerDmap + bit;
            if (block == 0 || overlapsReservedMetadata(block)) {
                runLength = 0;
                continue;
            }
            if (!free) {
                runLength = 0;
                continue;
            }
            if (!runLength) runStart = block;
            if (++runLength == blockCount) {
                if (!changeBlocks(runStart, blockCount, true, error)) return false;
                range->startBlock = runStart;
                range->blockCount = blockCount;
                return true;
            }
        }
    }
    if (error) *error = QStringLiteral("No contiguous JFS block range is available.");
    return false;
}

bool JfsVolumeUpdate::freeBlocks(const JfsBlockRange& range, QString* error) {
    if (!range.blockCount) {
        if (error) *error = QStringLiteral("The JFS free request is empty.");
        return false;
    }
    return changeBlocks(range.startBlock, range.blockCount, false, error);
}

bool JfsVolumeUpdate::allocateInode(std::uint32_t* inodeNumber, QString* error) {
    if (inodeNumber) *inodeNumber = 0;
    if (!state_ || !inodeNumber || !state_->io.write || !state_->io.flush) {
        if (error) *error = QStringLiteral(
            "The JFS update is inactive or the write callbacks are unavailable.");
        return false;
    }
    if (state_->info.state != kJfsCleanState) {
        if (error) *error = QStringLiteral(
            "JFS mutations require an unmounted, clean volume.");
        return false;
    }
    if (state_->inodeMapInfo.reportedFreeInodes !=
            state_->inodeMapInfo.verifiedFreeInodes ||
        state_->inodeMapInfo.reportedFreeInodes !=
            state_->inodeMapInfo.verifiedPersistentFreeInodes ||
        !state_->inodeMapInfo.iagCount) {
        if (error) *error = QStringLiteral("The JFS inode map counters are inconsistent.");
        return false;
    }

    std::array<std::uint8_t, kIagSize> control = {};
    if (!readMappedBytes(state_->io, state_->info.blockSize, state_->inodeMap,
                         0, control.data(), control.size()) ||
        readLe32(control.data() + 8) != state_->inodeMapInfo.reportedBackedInodes ||
        readLe32(control.data() + 12) != state_->inodeMapInfo.reportedFreeInodes) {
        if (error) *error = QStringLiteral("The JFS inode-map control page is inconsistent.");
        return false;
    }
    std::vector<std::uint64_t> agBacked(state_->blockMapInfo.allocationGroupCount, 0);
    std::vector<std::uint64_t> agFree(state_->blockMapInfo.allocationGroupCount, 0);
    std::vector<std::array<std::uint8_t, kIagSize> > iags(
        static_cast<std::size_t>(state_->inodeMapInfo.iagCount),
        std::array<std::uint8_t, kIagSize>());
    std::uint64_t countedFree = 0;
    std::uint64_t candidateInode = 0;
    std::size_t candidateIag = iags.size();
    std::uint32_t candidateExtent = 0;
    std::uint32_t candidateBit = 0;
    for (std::size_t iagNumber = 0; iagNumber < iags.size(); ++iagNumber) {
        std::array<std::uint8_t, kIagSize>& iag = iags[iagNumber];
        if (!readMappedBytes(state_->io, state_->info.blockSize, state_->inodeMap,
                (iagNumber + 1) * kIagSize, iag.data(), iag.size()) ||
            readLe32(iag.data() + 8) != iagNumber) {
            if (error) *error = QStringLiteral("JFS IAG %1 is invalid.")
                .arg(qulonglong(iagNumber));
            return false;
        }
        const std::uint64_t agStart = readLe64(iag.data());
        const std::uint64_t agNumber = agStart /
            state_->blockMapInfo.allocationGroupSize;
        if (agNumber >= agBacked.size()) {
            if (error) *error = QStringLiteral("JFS IAG %1 has an invalid allocation group.")
                .arg(qulonglong(iagNumber));
            return false;
        }
        std::uint32_t iagFree = 0;
        std::uint32_t freeExtents = 0;
        for (std::uint32_t extent = 0; extent < kExtentsPerIag; ++extent) {
            const std::uint8_t* pxd = iag.data() + kIagInodeExtentOffset +
                std::size_t(extent) * 8;
            const bool backed = pxdAddress(pxd) != 0 && pxdLength(pxd) != 0;
            if (!backed) {
                ++freeExtents;
                continue;
            }
            const std::uint32_t working = readLe32(iag.data() + 2048 + extent * 4);
            const std::uint32_t persistent = readLe32(iag.data() + 2560 + extent * 4);
            if (working != persistent) {
                if (error) *error = QStringLiteral(
                    "JFS working and persistent inode maps differ.");
                return false;
            }
            const std::uint32_t freeInExtent = 32 - countSetBits(working);
            const std::uint32_t summaryWord = readLe32(
                iag.data() + 32 + (extent / 32) * 4);
            const std::uint32_t extentSummaryWord = readLe32(
                iag.data() + 48 + (extent / 32) * 4);
            const bool summaryHasFree = !(summaryWord & (0x80000000U >> (extent % 32)));
            const bool summaryHasFreeExtent = !(extentSummaryWord &
                (0x80000000U >> (extent % 32)));
            if (summaryHasFree != (freeInExtent != 0) ||
                summaryHasFreeExtent != !backed) {
                if (error) *error = QStringLiteral(
                    "JFS IAG %1 extent %2 summary mismatch: backed=%3 free=%4 inode-summary=%5 extent-summary=%6.")
                    .arg(qulonglong(iagNumber)).arg(extent).arg(backed ? 1 : 0)
                    .arg(freeInExtent).arg(summaryHasFree ? 1 : 0)
                    .arg(summaryHasFreeExtent ? 1 : 0);
                return false;
            }
            iagFree += freeInExtent;
            if (candidateIag == iags.size() && freeInExtent >= 2 &&
                readLe32(iag.data() + 64) >= 2) {
                for (std::uint32_t bit = 0; bit < 32; ++bit) {
                    if (!(working & (0x80000000U >> bit))) {
                        const std::uint64_t inode = iagNumber * kInodesPerIag +
                            extent * 32 + bit;
                        if (inode >= kFirstFilesetObjectInode) {
                            candidateIag = iagNumber;
                            candidateExtent = extent;
                            candidateBit = bit;
                            candidateInode = inode;
                            break;
                        }
                    }
                }
            }
        }
        if (iagFree != readLe32(iag.data() + 64) ||
            freeExtents != readLe32(iag.data() + 68)) {
            if (error) *error = QStringLiteral("JFS IAG %1 free counters are inconsistent.")
                .arg(qulonglong(iagNumber));
            return false;
        }
        agBacked[std::size_t(agNumber)] += kInodesPerIag -
            std::uint64_t(freeExtents) * kInodesPerExtent;
        agFree[std::size_t(agNumber)] += iagFree;
        countedFree += iagFree;
    }
    if (countedFree != state_->inodeMapInfo.reportedFreeInodes) {
        if (error) *error = QStringLiteral("JFS global inode-free count does not match IAGs.");
        return false;
    }
    for (std::size_t ag = 0; ag < agFree.size(); ++ag) {
        const std::size_t offset = 2048 + ag * 16;
        if (readLe32(control.data() + offset + 8) != agBacked[ag] ||
            readLe32(control.data() + offset + 12) != agFree[ag]) {
            if (error) *error = QStringLiteral(
                "JFS allocation-group inode counters do not match IAGs.");
            return false;
        }
    }
    if (candidateIag == iags.size()) {
        if (error) *error = QStringLiteral(
            "No existing JFS inode extent has a safely allocatable inode.");
        return false;
    }

    std::array<std::uint8_t, kIagSize>& selected = iags[candidateIag];
    const std::uint32_t mask = 0x80000000U >> candidateBit;
    const std::size_t mapOffset = 2048 + std::size_t(candidateExtent) * 4;
    const std::uint32_t updated = readLe32(selected.data() + mapOffset) | mask;
    writeLe32(selected.data() + mapOffset, updated);
    writeLe32(selected.data() + 2560 + std::size_t(candidateExtent) * 4, updated);
    writeLe32(selected.data() + 64, readLe32(selected.data() + 64) - 1);
    const std::uint64_t agNumber = readLe64(selected.data()) /
        state_->blockMapInfo.allocationGroupSize;
    const std::size_t agOffset = 2048 + std::size_t(agNumber) * 16 + 12;
    writeLe32(control.data() + 12, readLe32(control.data() + 12) - 1);
    writeLe32(control.data() + agOffset, readLe32(control.data() + agOffset) - 1);
    if (!writeMappedBytes(state_->io, state_->info.blockSize, state_->inodeMap,
            (candidateIag + 1) * kIagSize, selected.data(), selected.size()) ||
        !writeMappedBytes(state_->io, state_->info.blockSize, state_->inodeMap,
            0, control.data(), control.size()) ||
        !state_->io.flush(state_->io.context)) {
        if (error) *error = QStringLiteral("Cannot write the JFS inode allocation map.");
        return false;
    }
    --state_->inodeMapInfo.reportedFreeInodes;
    --state_->inodeMapInfo.verifiedFreeInodes;
    --state_->inodeMapInfo.verifiedPersistentFreeInodes;
    *inodeNumber = static_cast<std::uint32_t>(candidateInode);
    Q_UNUSED(candidateExtent);
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::freeInode(std::uint32_t inodeNumber, QString* error) {
    if (!state_ || !state_->io.write || !state_->io.flush ||
        inodeNumber < kFirstFilesetObjectInode) {
        if (error) *error = QStringLiteral(
            "The JFS update is inactive or the inode number is reserved.");
        return false;
    }
    if (state_->info.state != kJfsCleanState) {
        if (error) *error = QStringLiteral(
            "JFS mutations require an unmounted, clean volume.");
        return false;
    }
    const std::uint32_t iagNumber = inodeNumber / kInodesPerIag;
    const std::uint32_t relative = inodeNumber % kInodesPerIag;
    const std::uint32_t extentNumber = relative / kInodesPerExtent;
    const std::uint32_t bitNumber = relative % kInodesPerExtent;
    if (iagNumber >= state_->inodeMapInfo.iagCount ||
        extentNumber >= kExtentsPerIag ||
        state_->inodeMapInfo.reportedFreeInodes !=
            state_->inodeMapInfo.verifiedFreeInodes ||
        state_->inodeMapInfo.reportedFreeInodes !=
            state_->inodeMapInfo.verifiedPersistentFreeInodes) {
        if (error) *error = QStringLiteral("The JFS inode map counters are inconsistent.");
        return false;
    }

    std::array<std::uint8_t, kIagSize> control = {};
    std::array<std::uint8_t, kIagSize> iag = {};
    if (!readMappedBytes(state_->io, state_->info.blockSize, state_->inodeMap,
                         0, control.data(), control.size()) ||
        !readMappedBytes(state_->io, state_->info.blockSize, state_->inodeMap,
                         (std::uint64_t(iagNumber) + 1) * kIagSize,
                         iag.data(), iag.size()) ||
        readLe32(iag.data() + 8) != iagNumber ||
        readLe32(control.data() + 8) != state_->inodeMapInfo.reportedBackedInodes ||
        readLe32(control.data() + 12) != state_->inodeMapInfo.reportedFreeInodes) {
        if (error) *error = QStringLiteral("The JFS inode-map pages are invalid.");
        return false;
    }
    const std::uint8_t* extent = iag.data() + kIagInodeExtentOffset +
        std::size_t(extentNumber) * 8;
    if (!pxdAddress(extent) || !pxdLength(extent)) {
        if (error) *error = QStringLiteral("The JFS inode extent is not backed.");
        return false;
    }
    const std::uint32_t mask = 0x80000000U >> bitNumber;
    const std::size_t mapOffset = 2048 + std::size_t(extentNumber) * 4;
    const std::uint32_t working = readLe32(iag.data() + mapOffset);
    const std::uint32_t persistent = readLe32(
        iag.data() + 2560 + std::size_t(extentNumber) * 4);
    if (working != persistent || !(working & mask)) {
        if (error) *error = QStringLiteral(
            "The JFS inode is free or its working and persistent maps disagree.");
        return false;
    }
    std::uint32_t iagFree = 0;
    for (std::uint32_t extentIndex = 0; extentIndex < kExtentsPerIag;
         ++extentIndex) {
        const std::uint8_t* pxd = iag.data() + kIagInodeExtentOffset +
            std::size_t(extentIndex) * 8;
        const bool backed = pxdAddress(pxd) != 0 && pxdLength(pxd) != 0;
        const std::uint32_t extentWorking = readLe32(
            iag.data() + 2048 + std::size_t(extentIndex) * 4);
        const std::uint32_t extentPersistent = readLe32(
            iag.data() + 2560 + std::size_t(extentIndex) * 4);
        if (!backed) continue;
        const std::size_t summaryOffset = 32 +
            std::size_t(extentIndex / 32) * 4;
        const std::size_t extentSummaryOffset = 48 +
            std::size_t(extentIndex / 32) * 4;
        const std::uint32_t extentMask = 0x80000000U >> (extentIndex % 32);
        const bool summaryHasFree =
            !(readLe32(iag.data() + summaryOffset) & extentMask);
        const bool summaryHasFreeExtent =
            !(readLe32(iag.data() + extentSummaryOffset) & extentMask);
        if (summaryHasFreeExtent || extentWorking != extentPersistent ||
            summaryHasFree != (countSetBits(extentWorking) < 32)) {
            if (error) *error = QStringLiteral(
                "JFS IAG inode extent maps or summaries are inconsistent.");
            return false;
        }
        if (backed) iagFree += 32 - countSetBits(extentWorking);
    }
    if (iagFree != readLe32(iag.data() + 64) ||
        state_->inodeMapInfo.reportedFreeInodes == 0 ||
        readLe32(control.data() + 12) == 0 || iagFree >= kInodesPerIag) {
        if (error) *error = QStringLiteral("The JFS inode-free counters would overflow.");
        return false;
    }
    const std::uint64_t allocationGroup = readLe64(iag.data()) /
        state_->blockMapInfo.allocationGroupSize;
    if (allocationGroup >= state_->blockMapInfo.allocationGroupCount) {
        if (error) *error = QStringLiteral("The JFS inode allocation group is invalid.");
        return false;
    }
    const std::size_t groupCounterOffset = 2048 +
        std::size_t(allocationGroup) * 16 + 12;
    const std::uint32_t groupFree = readLe32(control.data() + groupCounterOffset);
    if (!groupFree || groupFree == (std::numeric_limits<std::uint32_t>::max)()) {
        if (error) *error = QStringLiteral(
            "The JFS allocation-group inode-free counter is inconsistent.");
        return false;
    }

    std::uint64_t inodeOffset = 0;
    std::array<std::uint8_t, kInodeSize> clearedInode = {};
    if (!locateFilesetInode(state_->io, state_->info.blockSize, state_->inodeMap,
                            inodeNumber, &inodeOffset) ||
        !state_->io.write(state_->io.context, static_cast<std::int64_t>(inodeOffset),
                          clearedInode.data(), clearedInode.size())) {
        if (error) *error = QStringLiteral("Cannot clear the JFS inode before freeing it.");
        return false;
    }

    writeLe32(iag.data() + mapOffset, working & ~mask);
    writeLe32(iag.data() + 2560 + std::size_t(extentNumber) * 4,
              persistent & ~mask);
    writeLe32(iag.data() + 64, readLe32(iag.data() + 64) + 1);
    if (working == (std::numeric_limits<std::uint32_t>::max)()) {
        const std::size_t summaryOffset = 32 + std::size_t(extentNumber / 32) * 4;
        const std::uint32_t summary = readLe32(iag.data() + summaryOffset);
        writeLe32(iag.data() + summaryOffset,
                  summary & ~(0x80000000U >> (extentNumber % 32)));
    }
    writeLe32(control.data() + 12, readLe32(control.data() + 12) + 1);
    writeLe32(control.data() + groupCounterOffset, groupFree + 1);
    if (!writeMappedBytes(state_->io, state_->info.blockSize, state_->inodeMap,
            (std::uint64_t(iagNumber) + 1) * kIagSize, iag.data(), iag.size()) ||
        !writeMappedBytes(state_->io, state_->info.blockSize, state_->inodeMap,
            0, control.data(), control.size()) ||
        !state_->io.flush(state_->io.context)) {
        if (error) *error = QStringLiteral("Cannot update the JFS inode allocation map.");
        return false;
    }
    ++state_->inodeMapInfo.reportedFreeInodes;
    ++state_->inodeMapInfo.verifiedFreeInodes;
    ++state_->inodeMapInfo.verifiedPersistentFreeInodes;
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::blockMapInfo(JfsBlockMapInfo* info, QString* error) const {
    if (!state_ || !info) {
        if (error) *error = QStringLiteral("The JFS update is inactive or output is invalid.");
        return false;
    }
    *info = state_->blockMapInfo;
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::inodeMapInfo(JfsInodeMapInfo* info, QString* error) const {
    if (!state_ || !info) {
        if (error) *error = QStringLiteral("The JFS update is inactive or output is invalid.");
        return false;
    }
    *info = state_->inodeMapInfo;
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::replaceFileData(const QByteArray& entryPathUtf8,
                                      const QByteArray& payload,
                                      QString* error) {
    QBuffer source;
    source.setData(payload);
    if (!source.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("Cannot open the JFS payload buffer.");
        return false;
    }
    return replaceFileFromDevice(entryPathUtf8, &source,
                                 static_cast<std::uint64_t>(payload.size()), error);
}

bool JfsVolumeUpdate::replaceFileFromDevice(const QByteArray& entryPathUtf8,
                                            QIODevice* source,
                                            std::uint64_t payloadSize,
                                            QString* error) {
    if (!state_ || !state_->io.write || !state_->io.flush ||
        entryPathUtf8.contains('\0') || !source || !source->isReadable()) {
        if (error) *error = QStringLiteral(
            "The JFS update, payload source, or path is invalid.");
        return false;
    }
    if (state_->info.state != kJfsCleanState) {
        if (error) *error = QStringLiteral(
            "JFS mutations require an unmounted, clean volume.");
        return false;
    }
    QString path = QString::fromUtf8(entryPathUtf8.constData(), entryPathUtf8.size());
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QStringList components;
    QString component;
    for (QChar ch : path) {
        if (ch == QLatin1Char('/')) {
            if (!component.isEmpty()) components.push_back(component);
            component.clear();
        } else {
            component.append(ch);
        }
    }
    if (!component.isEmpty()) components.push_back(component);
    if (components.isEmpty()) {
        if (error) *error = QStringLiteral("The JFS replacement path is empty.");
        return false;
    }
    for (const QString& part : components) {
        if (part == QLatin1String(".") || part == QLatin1String("..")) {
            if (error) *error = QStringLiteral(
                "Relative traversal is not a valid JFS writer path.");
            return false;
        }
    }

    const QString name = components.takeLast();
    const QByteArray parentPath = components.join(QLatin1String("/")).toUtf8();
    std::vector<JfsDirectoryEntry> entries;
    if (!listDirectory(parentPath, &entries, error)) return false;
    const Qt::CaseSensitivity sensitivity = state_->info.os2CaseInsensitive
        ? Qt::CaseInsensitive : Qt::CaseSensitive;
    std::uint32_t inodeNumber = 0;
    for (const JfsDirectoryEntry& entry : entries) {
        if (QString::compare(QString::fromUtf8(entry.nameUtf8.c_str()), name,
                             sensitivity) == 0) {
            inodeNumber = entry.inode;
            break;
        }
    }
    if (!inodeNumber) {
        if (error) *error = QStringLiteral("The JFS file to replace was not found.");
        return false;
    }
    JfsInode inode = readFilesetInode(state_->io, state_->info.blockSize,
                                      state_->inodeMap, inodeNumber);
    if (!inode.valid || (inode.mode & 0xF000U) != 0x8000U) {
        if (error) *error = QStringLiteral("Only an existing regular JFS file can be replaced.");
        return false;
    }
    const std::uint8_t* root = inode.raw.data() + 224;
    const std::uint16_t rootNext = readLe16(root + 18);
    const std::uint16_t rootMax = readLe16(root + 20);
    if (!(root[16] & kBtRoot) || rootNext < 2 || rootNext > rootMax ||
        rootMax > 18) {
        if (error) *error = QStringLiteral("The JFS file extent tree is invalid.");
        return false;
    }
    const std::vector<JfsExtent> oldExtents = inodeExtents(
        state_->io, state_->info.blockSize, inode);
    if (inode.size && oldExtents.empty()) {
        if (error) *error = QStringLiteral("The existing JFS file extents are unreadable.");
        return false;
    }
    std::vector<JfsBlockRange> oldTreePages;
    std::set<std::uint64_t> visitedTreePages;
    if (!collectXtreePages(state_->io, state_->info.blockSize,
            inode.raw.data() + 224, inode.raw.size() - 224, true,
            &oldTreePages, &visitedTreePages, 0)) {
        if (error) *error = QStringLiteral("The existing JFS file extent tree is unreadable.");
        return false;
    }
    std::vector<std::pair<std::uint64_t, std::uint64_t> > physicalRanges;
    std::vector<JfsBlockRange> oldAllocationRanges;
    for (const JfsExtent& extent : oldExtents) {
        if (!extent.blockCount || extent.physicalBlock >
                state_->blockMapInfo.blockCount || extent.blockCount >
                state_->blockMapInfo.blockCount - extent.physicalBlock ||
            (extent.flags & 0x10U)) {
            if (error) *error = QStringLiteral(
                "The existing JFS file uses an invalid or shared extent.");
            return false;
        }
        physicalRanges.push_back(std::make_pair(extent.physicalBlock,
            extent.physicalBlock + extent.blockCount));
        JfsBlockRange range;
        range.startBlock = extent.physicalBlock;
        range.blockCount = extent.blockCount;
        oldAllocationRanges.push_back(range);
    }
    for (const JfsBlockRange& page : oldTreePages) {
        if (!page.blockCount || page.startBlock > state_->blockMapInfo.blockCount ||
            page.blockCount > state_->blockMapInfo.blockCount - page.startBlock) {
            if (error) *error = QStringLiteral("The existing JFS extent-tree page is out of range.");
            return false;
        }
        physicalRanges.push_back(std::make_pair(page.startBlock,
            page.startBlock + page.blockCount));
        oldAllocationRanges.push_back(page);
    }
    std::sort(physicalRanges.begin(), physicalRanges.end());
    for (std::size_t i = 1; i < physicalRanges.size(); ++i) {
        if (physicalRanges[i].first < physicalRanges[i - 1].second) {
            if (error) *error = QStringLiteral(
                "The existing JFS file has overlapping physical extents.");
            return false;
        }
    }

    const std::uint32_t blockSize = state_->info.blockSize;
    const std::uint64_t newBlockCount64 = payloadSize
        ? (payloadSize + blockSize - 1) / blockSize : 0;
    if (newBlockCount64 > 0x00FFFFFFU ||
        (newBlockCount64 && rootMax < 3)) {
        if (error) *error = QStringLiteral(
            "The replacement does not fit in one inline JFS extent-tree root.");
        return false;
    }
    JfsBlockRange newRange;
    if (newBlockCount64 && !allocateBlocks(
            static_cast<std::uint32_t>(newBlockCount64), &newRange, error))
        return false;
    const auto releaseStagedRange = [this, &newRange](QString* operationError) {
        if (!newRange.blockCount) return true;
        QString rollbackError;
        if (freeBlocks(newRange, &rollbackError)) return true;
        if (operationError) {
            *operationError += QStringLiteral(" Rollback failed: %1")
                .arg(rollbackError);
        }
        return false;
    };
    if (newRange.blockCount) {
        std::int64_t startOffset = 0;
        if (!blockOffset(newRange.startBlock, blockSize, &startOffset)) {
            if (error) *error = QStringLiteral("The new JFS extent is out of range.");
            releaseStagedRange(error);
            return false;
        }
        std::array<std::uint8_t, 64 * 1024> zeros = {};
        const std::uint64_t allocatedBytes =
            std::uint64_t(newRange.blockCount) * blockSize;
        std::uint64_t cleared = 0;
        while (cleared < allocatedBytes) {
            const std::uint64_t count = qMin<std::uint64_t>(
                zeros.size(), allocatedBytes - cleared);
            if (!state_->io.write(state_->io.context,
                    startOffset + static_cast<std::int64_t>(cleared),
                    zeros.data(), static_cast<std::int64_t>(count))) {
                if (error) *error = QStringLiteral("Cannot initialize the new JFS extent.");
                releaseStagedRange(error);
                return false;
            }
            cleared += count;
        }
        std::array<std::uint8_t, 1024 * 1024> buffer = {};
        std::uint64_t copied = 0;
        while (copied < payloadSize) {
            const qint64 request = static_cast<qint64>(qMin<std::uint64_t>(
                buffer.size(), payloadSize - copied));
            const qint64 count = source->read(
                reinterpret_cast<char*>(buffer.data()), request);
            if (count <= 0 || !state_->io.write(state_->io.context,
                    startOffset + static_cast<std::int64_t>(copied),
                    buffer.data(), count)) {
                if (error) *error = source->errorString().isEmpty()
                    ? QStringLiteral("Cannot write the replacement JFS payload.")
                    : source->errorString();
                releaseStagedRange(error);
                return false;
            }
            std::vector<std::uint8_t> verify(static_cast<std::size_t>(count));
            if (!readBytes(state_->io,
                    static_cast<std::uint64_t>(startOffset) + copied,
                    verify.data(), static_cast<std::uint64_t>(count)) ||
                std::memcmp(verify.data(), buffer.data(),
                            static_cast<std::size_t>(count)) != 0) {
                if (error) *error = QStringLiteral(
                    "JFS payload verification failed after writing the staged extent.");
                releaseStagedRange(error);
                return false;
            }
            copied += static_cast<std::uint64_t>(count);
        }
        if (!source->atEnd()) {
            if (error) *error = QStringLiteral(
                "The JFS payload source changed while it was being copied.");
            releaseStagedRange(error);
            return false;
        }
        if (!state_->io.flush(state_->io.context)) {
            if (error) *error = QStringLiteral("Cannot flush the replacement JFS payload.");
            releaseStagedRange(error);
            return false;
        }
    }

    std::uint8_t* newRoot = inode.raw.data() + 224;
    std::memset(newRoot, 0, std::size_t(rootMax) * 16);
    newRoot[16] = kDxdIndex | kBtRoot | kBtLeaf;
    writeLe16(newRoot + 18, newRange.blockCount ? 3 : 2);
    writeLe16(newRoot + 20, rootMax);
    if (newRange.blockCount) {
        std::uint8_t* xad = newRoot + 2 * 16;
        writePxd(xad + 8, newRange.startBlock, newRange.blockCount);
    }
    writeLe64(inode.raw.data() + 24, payloadSize);
    writeLe64(inode.raw.data() + 32, newRange.blockCount);
    std::uint64_t inodeOffset = 0;
    if (!locateFilesetInode(state_->io, blockSize, state_->inodeMap,
                            inodeNumber, &inodeOffset) ||
        !state_->io.write(state_->io.context, static_cast<std::int64_t>(inodeOffset),
                          inode.raw.data(), inode.raw.size()) ||
        !state_->io.flush(state_->io.context)) {
        if (error) *error = QStringLiteral("Cannot write the JFS file inode.");
        return false;
    }
    for (const JfsBlockRange& oldRange : oldAllocationRanges)
        if (!freeBlocks(oldRange, error)) return false;
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::rewriteDirectory(
        const QByteArray& path, const std::vector<JfsDirectoryEntry>& entries,
        QString* error) {
    if (!state_ || !state_->io.write || !state_->io.flush || path.contains('\0')) {
        if (error) *error = QStringLiteral(
            "The JFS update is inactive or the directory path is invalid.");
        return false;
    }
    if (state_->info.state != kJfsCleanState) {
        if (error) *error = QStringLiteral(
            "JFS directory updates require an unmounted, clean volume.");
        return false;
    }
    const bool indexed = (state_->info.flags & kJfsDirectoryIndexFlag) != 0;
    QString normalized = QString::fromUtf8(path.constData(), path.size());
    normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QStringList components;
    QString component;
    for (QChar ch : normalized) {
        if (ch == QLatin1Char('/')) {
            if (!component.isEmpty()) components.push_back(component);
            component.clear();
        } else {
            component.append(ch);
        }
    }
    if (!component.isEmpty()) components.push_back(component);
    for (const QString& name : components) {
        if (name == QLatin1String(".") || name == QLatin1String("..")) {
            if (error) *error = QStringLiteral(
                "Relative traversal is not a valid JFS writer path.");
            return false;
        }
    }

    JfsInode directory = readFilesetInode(state_->io, state_->info.blockSize,
                                          state_->inodeMap, kRootInode);
    for (const QString& name : components) {
        const bool isDirectory = (directory.mode & 0xF000U) == 0x4000U ||
            (state_->info.os2CaseInsensitive &&
             (directory.mode & kOs2DirectoryMode) != 0);
        if (!directory.valid || !isDirectory) {
            if (error) *error = QStringLiteral(
                "A JFS path component is not a directory.");
            return false;
        }
        const std::vector<JfsDirectoryRecord> current = readDirectoryRecords(
            state_->io, state_->info.blockSize, indexed, directory);
        bool found = false;
        for (const JfsDirectoryRecord& record : current) {
            const QString existing = QString::fromUtf8(record.nameUtf8);
            const Qt::CaseSensitivity sensitivity = state_->info.os2CaseInsensitive
                ? Qt::CaseInsensitive : Qt::CaseSensitive;
            if (QString::compare(existing, name, sensitivity) != 0) continue;
            directory = readFilesetInode(state_->io, state_->info.blockSize,
                                         state_->inodeMap, record.inode);
            found = directory.valid;
            break;
        }
        if (!found) {
            if (error) *error = QStringLiteral(
                "A JFS directory path component was not found.");
            return false;
        }
    }
    const bool isDirectory = (directory.mode & 0xF000U) == 0x4000U ||
        (state_->info.os2CaseInsensitive &&
         (directory.mode & kOs2DirectoryMode) != 0);
    const std::uint8_t* oldRoot = directory.raw.data() + 224;
    std::vector<JfsBlockRange> oldDirectoryBlocks;
    const std::uint8_t oldRootType = oldRoot[16] &
        (kBtRoot | kBtLeaf | kBtInternal);
    if (!directory.valid || !isDirectory || !(oldRoot[16] & kBtRoot) ||
        (oldRootType != (kBtRoot | kBtLeaf) &&
         oldRootType != (kBtRoot | kBtInternal))) {
        if (error) *error = QStringLiteral("The target JFS directory root is invalid.");
        return false;
    }
    if (oldRootType == (kBtRoot | kBtInternal)) {
        std::vector<std::uint8_t> root(directory.raw.begin() + 224,
                                       directory.raw.end());
        std::set<std::uint64_t> visited;
        if (!collectDtreeBlocks(state_->io, state_->info.blockSize, root, true,
                                &oldDirectoryBlocks, &visited, 0)) {
            if (error) *error = QStringLiteral(
                "The existing JFS directory tree cannot be safely rebuilt.");
            return false;
        }
    }

    struct EncodedEntry {
        QString name;
        std::vector<ushort> characters;
        std::uint32_t inode;
        std::uint32_t slotCount;
    };
    std::vector<EncodedEntry> sorted;
    sorted.reserve(entries.size());
    std::uint32_t usedSlots = 0;
    const std::uint32_t leafHeadCapacity = indexed ? 11 : 13;
    for (const JfsDirectoryEntry& entry : entries) {
        if (entry.nameUtf8.size() > 1020) {
            if (error) *error = QStringLiteral("A JFS name exceeds 255 UTF-16 units.");
            return false;
        }
        const QString name = QString::fromUtf8(entry.nameUtf8.data(),
                                               int(entry.nameUtf8.size()));
        const JfsInode child = readFilesetInode(state_->io,
            state_->info.blockSize, state_->inodeMap, entry.inode);
        const std::uint32_t childType = child.mode & 0xF000U;
        const bool childDirectory = childType == 0x4000U ||
            (state_->info.os2CaseInsensitive &&
             (child.mode & kOs2DirectoryMode) != 0);
        if (entry.inode == 0 || entry.nameUtf8.empty() ||
            !child.valid || (!childDirectory && childType != 0x8000U &&
                             childType != 0xA000U) ||
            name.toUtf8().toStdString() != entry.nameUtf8 ||
            name == QLatin1String(".") || name == QLatin1String("..") ||
            name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\')) ||
            name.contains(QChar(0)) || name.size() > 255) {
            if (error) *error = QStringLiteral("A JFS directory entry is invalid.");
            return false;
        }
        EncodedEntry encoded;
        encoded.name = name;
        const ushort* utf16 = name.utf16();
        encoded.characters.assign(utf16, utf16 + name.size());
        encoded.inode = entry.inode;
        encoded.slotCount = 1 + (encoded.characters.size() > leafHeadCapacity
            ? (static_cast<std::uint32_t>(encoded.characters.size() -
                leafHeadCapacity) + 14) / 15
            : 0);
        usedSlots += encoded.slotCount;
        sorted.push_back(encoded);
    }
    const Qt::CaseSensitivity sensitivity = state_->info.os2CaseInsensitive
        ? Qt::CaseInsensitive : Qt::CaseSensitive;
    std::stable_sort(sorted.begin(), sorted.end(),
        [sensitivity](const EncodedEntry& left, const EncodedEntry& right) {
            const int comparison = QString::compare(left.name, right.name, sensitivity);
            return comparison == 0 ? left.name < right.name : comparison < 0;
        });
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (QString::compare(sorted[i - 1].name, sorted[i].name,
                             sensitivity) == 0) {
            if (error) *error = QStringLiteral(
                "Duplicate JFS directory names are not allowed.");
            return false;
        }
    }

    if (usedSlots > 8) {
        const std::uint32_t blockSize = state_->info.blockSize;
        if (blockSize > kDmapPageBytes || kDmapPageBytes % blockSize) {
            if (error) *error = QStringLiteral(
                "The JFS block size cannot represent external directory pages.");
            return false;
        }
        const std::uint32_t pageBlocks = kDmapPageBytes / blockSize;
        std::vector<EncodedJfsEntry> treeEntries;
        treeEntries.reserve(sorted.size());
        for (const EncodedEntry& entry : sorted) {
            EncodedJfsEntry encoded;
            encoded.name = entry.name;
            encoded.characters = entry.characters;
            encoded.inode = entry.inode;
            encoded.leafSlots = entry.slotCount;
            encoded.internalSlots = nameSlotCount(encoded.characters.size(), 11);
            treeEntries.push_back(encoded);
        }

        std::vector<std::vector<EncodedJfsEntry> > leafGroups;
        std::vector<EncodedJfsEntry> leafGroup;
        std::uint32_t leafUsedSlots = 0;
        for (const EncodedJfsEntry& entry : treeEntries) {
            if (entry.leafSlots > 123) {
                if (error) *error = QStringLiteral("A JFS name exceeds a leaf page.");
                return false;
            }
            if (!leafGroup.empty() && leafUsedSlots + entry.leafSlots > 123) {
                leafGroups.push_back(leafGroup);
                leafGroup.clear();
                leafUsedSlots = 0;
            }
            leafGroup.push_back(entry);
            leafUsedSlots += entry.leafSlots;
        }
        if (!leafGroup.empty()) leafGroups.push_back(leafGroup);

        std::vector<JfsBlockRange> allocatedRanges;
        const auto rollbackAllocations = [this, &allocatedRanges, error]() {
            QString rollbackError;
            for (std::vector<JfsBlockRange>::const_reverse_iterator it =
                     allocatedRanges.rbegin(); it != allocatedRanges.rend(); ++it) {
                if (!freeBlocks(*it, &rollbackError) && error)
                    *error += QStringLiteral(" Rollback failed: %1").arg(rollbackError);
            }
        };
        std::vector<JfsTreeNodeRef> level;
        for (const std::vector<EncodedJfsEntry>& group : leafGroups) {
            JfsBlockRange range;
            if (!allocateBlocks(pageBlocks, &range, error)) {
                rollbackAllocations();
                return false;
            }
            allocatedRanges.push_back(range);
            JfsTreeNodeRef ref;
            ref.firstName = group.front().name;
            ref.range = range;
            level.push_back(ref);
        }

        for (std::size_t groupIndex = 0; groupIndex < leafGroups.size(); ++groupIndex) {
            const std::vector<EncodedJfsEntry>& group = leafGroups[groupIndex];
            const JfsBlockRange& range = level[groupIndex].range;
            const std::uint64_t previous = groupIndex
                ? level[groupIndex - 1].range.startBlock : 0;
            const std::uint64_t next = groupIndex + 1 < level.size()
                ? level[groupIndex + 1].range.startBlock : 0;
            std::uint32_t usedSlotCount = 0;
            for (const EncodedJfsEntry& entry : group)
                usedSlotCount += entry.leafSlots;
            std::vector<std::uint8_t> page;
            initializeExternalDtreePage(&page, kBtLeaf,
                static_cast<std::uint32_t>(group.size()), usedSlotCount, range,
                previous, next);
            std::uint32_t nextSlot = 1;
            const std::size_t stblOffset = 124 * 32;
            for (std::size_t i = 0; i < group.size(); ++i) {
                const std::uint32_t headSlot = nextSlot++;
                page[stblOffset + i] = static_cast<std::uint8_t>(headSlot);
                writeLe32(page.data() + std::size_t(headSlot) * 32,
                          group[i].inode);
                writeDirectoryName(page.data(), headSlot, leafHeadCapacity, false,
                                   group[i].characters, &nextSlot);
            }
            std::int64_t pageOffset = 0;
            if (!blockOffset(range.startBlock, blockSize, &pageOffset) ||
                !state_->io.write(state_->io.context, pageOffset,
                                  page.data(), page.size())) {
                if (error) *error = QStringLiteral(
                    "Cannot write an external JFS directory leaf.");
                rollbackAllocations();
                return false;
            }
        }

        const auto rootSlotCost = [](const std::vector<JfsTreeNodeRef>& refs) {
            std::uint32_t usedSlotCount = 0;
            for (std::size_t i = 0; i < refs.size(); ++i) {
                const std::size_t length = i ? std::size_t(refs[i].firstName.size()) : 0;
                usedSlotCount += nameSlotCount(length, 11);
            }
            return usedSlotCount;
        };
        while (level.size() > 8 || rootSlotCost(level) > 8) {
            std::vector<JfsTreeNodeRef> nextLevel;
            std::vector<std::vector<JfsTreeNodeRef> > groups;
            std::vector<JfsTreeNodeRef> group;
            std::uint32_t usedSlotCount = 0;
            for (const JfsTreeNodeRef& child : level) {
                const std::uint32_t childSlots = group.empty()
                    ? 1 : nameSlotCount(std::size_t(child.firstName.size()), 11);
                if (!group.empty() && usedSlotCount + childSlots > 123) {
                    groups.push_back(group);
                    group.clear();
                    usedSlotCount = 0;
                }
                group.push_back(child);
                usedSlotCount += group.size() == 1 ? 1 : childSlots;
            }
            if (!group.empty()) groups.push_back(group);
            if (groups.size() >= level.size()) {
                if (error) *error = QStringLiteral(
                    "The JFS directory tree cannot be represented safely.");
                rollbackAllocations();
                return false;
            }
            for (const std::vector<JfsTreeNodeRef>& children : groups) {
                JfsBlockRange range;
                if (!allocateBlocks(pageBlocks, &range, error)) {
                    rollbackAllocations();
                    return false;
                }
                allocatedRanges.push_back(range);
                JfsTreeNodeRef ref;
                ref.firstName = children.front().firstName;
                ref.range = range;
                nextLevel.push_back(ref);
                std::uint32_t childSlotCount = 0;
                for (std::size_t i = 0; i < children.size(); ++i)
                    childSlotCount += i ? nameSlotCount(
                        std::size_t(children[i].firstName.size()), 11) : 1;
                std::vector<std::uint8_t> page;
                initializeExternalDtreePage(&page, kBtInternal,
                    static_cast<std::uint32_t>(children.size()), childSlotCount,
                    range, 0, 0);
                std::uint32_t nextSlot = 1;
                const std::size_t stblOffset = 124 * 32;
                for (std::size_t i = 0; i < children.size(); ++i) {
                    const std::uint32_t headSlot = nextSlot++;
                    page[stblOffset + i] = static_cast<std::uint8_t>(headSlot);
                    std::uint8_t* head = page.data() + std::size_t(headSlot) * 32;
                    writePxd(head, children[i].range.startBlock,
                             children[i].range.blockCount);
                    const QString key = i ? children[i].firstName : QString();
                    std::vector<ushort> characters;
                    const ushort* raw = key.utf16();
                    characters.assign(raw, raw + key.size());
                    writeDirectoryName(page.data(), headSlot, 11, true,
                                       characters, &nextSlot);
                }
                std::int64_t pageOffset = 0;
                if (!blockOffset(range.startBlock, blockSize, &pageOffset) ||
                    !state_->io.write(state_->io.context, pageOffset,
                                      page.data(), page.size())) {
                    if (error) *error = QStringLiteral(
                        "Cannot write an external JFS directory index page.");
                    rollbackAllocations();
                    return false;
                }
            }
            level.swap(nextLevel);
        }
        if (!state_->io.flush(state_->io.context)) {
            if (error) *error = QStringLiteral(
                "Cannot flush external JFS directory pages.");
            rollbackAllocations();
            return false;
        }
        std::array<std::uint8_t, kInodeSize> updatedInode = directory.raw;
        std::uint8_t* root = updatedInode.data() + 224;
        std::array<std::uint8_t, 288> rebuiltRoot = {};
        rebuiltRoot[16] = (oldRoot[16] & 0x80U) | kBtRoot | kBtInternal;
        rebuiltRoot[17] = static_cast<std::uint8_t>(level.size());
        rebuiltRoot[18] = static_cast<std::uint8_t>(8 - rootSlotCost(level));
        std::uint32_t rootNextSlot = 1;
        rebuiltRoot[19] = rootSlotCost(level) < 8
            ? static_cast<std::uint8_t>(1 + rootSlotCost(level))
            : static_cast<std::uint8_t>(-1);
        writeLe32(rebuiltRoot.data() + 20, readLe32(oldRoot + 20));
        rebuiltRoot[24] = static_cast<std::uint8_t>(rootNextSlot);
        for (std::size_t i = 0; i < level.size(); ++i) {
            const std::uint32_t headSlot = rootNextSlot++;
            rebuiltRoot[24 + i] = static_cast<std::uint8_t>(headSlot);
            std::uint8_t* head = rebuiltRoot.data() + std::size_t(headSlot) * 32;
            writePxd(head, level[i].range.startBlock, level[i].range.blockCount);
            const QString key = i ? level[i].firstName : QString();
            std::vector<ushort> characters;
            const ushort* raw = key.utf16();
            characters.assign(raw, raw + key.size());
            writeDirectoryName(rebuiltRoot.data(), headSlot, 11, true,
                               characters, &rootNextSlot);
        }
        for (std::uint32_t slot = rootNextSlot; slot <= 8; ++slot)
            rebuiltRoot[std::size_t(slot) * 32] = slot < 8
                ? static_cast<std::uint8_t>(slot + 1)
                : static_cast<std::uint8_t>(-1);
        std::memcpy(root, rebuiltRoot.data(), rebuiltRoot.size());
        std::uint64_t oldBlockCount = 0;
        for (const JfsBlockRange& range : oldDirectoryBlocks)
            oldBlockCount += range.blockCount;
        std::uint64_t newBlockCount = 0;
        for (const JfsBlockRange& range : allocatedRanges)
            newBlockCount += range.blockCount;
        const std::uint64_t inodeBlocks = readLe64(updatedInode.data() + 32);
        if (oldBlockCount > inodeBlocks ||
            newBlockCount > (std::numeric_limits<std::uint64_t>::max)() -
                (inodeBlocks - oldBlockCount)) {
            if (error) *error = QStringLiteral("The JFS directory block count is invalid.");
            rollbackAllocations();
            return false;
        }
        writeLe64(updatedInode.data() + 24,
                  std::uint64_t(allocatedRanges.size()) * kDmapPageBytes);
        writeLe64(updatedInode.data() + 32,
                  inodeBlocks - oldBlockCount + newBlockCount);
        std::uint64_t inodeOffset = 0;
        if (!locateFilesetInode(state_->io, blockSize, state_->inodeMap,
                directory.number, &inodeOffset) ||
            !state_->io.write(state_->io.context,
                static_cast<std::int64_t>(inodeOffset), updatedInode.data(),
                updatedInode.size()) || !state_->io.flush(state_->io.context)) {
            if (error) *error = QStringLiteral("Cannot publish the external JFS directory root.");
            rollbackAllocations();
            return false;
        }
        for (const JfsBlockRange& range : oldDirectoryBlocks)
            if (!freeBlocks(range, error)) return false;
        if (error) error->clear();
        return true;
    }

    std::array<std::uint8_t, kInodeSize> updatedInode = directory.raw;
    std::uint8_t* root = updatedInode.data() + 224;
    std::array<std::uint8_t, 288> rebuilt = {};
    rebuilt[16] = (oldRoot[16] & 0x80U) | kBtRoot | kBtLeaf;
    rebuilt[17] = static_cast<std::uint8_t>(sorted.size());
    rebuilt[18] = static_cast<std::uint8_t>(8 - usedSlots);
    writeLe32(rebuilt.data() + 20, readLe32(oldRoot + 20));
    std::uint32_t nextSlot = 1;
    for (std::size_t entryIndex = 0; entryIndex < sorted.size(); ++entryIndex) {
        const EncodedEntry& entry = sorted[entryIndex];
        const std::uint32_t headSlot = nextSlot++;
        rebuilt[24 + entryIndex] = static_cast<std::uint8_t>(headSlot);
        std::uint8_t* head = rebuilt.data() + std::size_t(headSlot) * 32;
        writeLe32(head, entry.inode);
        const std::uint32_t firstCount = qMin<std::uint32_t>(
            leafHeadCapacity, static_cast<std::uint32_t>(entry.characters.size()));
        const std::uint32_t continuationCount = entry.slotCount - 1;
        head[4] = continuationCount ? static_cast<std::uint8_t>(headSlot + 1)
                                    : static_cast<std::uint8_t>(-1);
        head[5] = static_cast<std::uint8_t>(entry.characters.size());
        for (std::uint32_t i = 0; i < firstCount; ++i)
            writeLe16(head + 6 + i * 2, entry.characters[i]);
        std::uint32_t copied = firstCount;
        for (std::uint32_t part = 0; part < continuationCount; ++part) {
            const std::uint32_t slot = nextSlot++;
            std::uint8_t* continuation = rebuilt.data() + std::size_t(slot) * 32;
            continuation[0] = part + 1 < continuationCount
                ? static_cast<std::uint8_t>(slot + 1)
                : static_cast<std::uint8_t>(-1);
            const std::uint32_t count = qMin<std::uint32_t>(15,
                static_cast<std::uint32_t>(entry.characters.size()) - copied);
            continuation[1] = static_cast<std::uint8_t>(count);
            for (std::uint32_t i = 0; i < count; ++i)
                writeLe16(continuation + 2 + i * 2,
                          entry.characters[copied + i]);
            copied += count;
        }
    }
    rebuilt[19] = nextSlot <= 8 ? static_cast<std::uint8_t>(nextSlot)
                                : static_cast<std::uint8_t>(-1);
    for (std::uint32_t slot = nextSlot; slot <= 8; ++slot) {
        std::uint8_t* freeSlot = rebuilt.data() + std::size_t(slot) * 32;
        freeSlot[0] = slot < 8 ? static_cast<std::uint8_t>(slot + 1)
                               : static_cast<std::uint8_t>(-1);
    }
    std::memcpy(root, rebuilt.data(), rebuilt.size());
    std::uint64_t oldBlockCount = 0;
    for (const JfsBlockRange& range : oldDirectoryBlocks)
        oldBlockCount += range.blockCount;
    const std::uint64_t inodeBlocks = readLe64(updatedInode.data() + 32);
    if (oldBlockCount > inodeBlocks) {
        if (error) *error = QStringLiteral("The JFS directory block count is invalid.");
        return false;
    }
    writeLe64(updatedInode.data() + 24, 288);
    writeLe64(updatedInode.data() + 32, inodeBlocks - oldBlockCount);
    std::uint64_t inodeOffset = 0;
    if (!locateFilesetInode(state_->io, state_->info.blockSize, state_->inodeMap,
                            directory.number, &inodeOffset) ||
        !state_->io.write(state_->io.context, static_cast<std::int64_t>(inodeOffset),
                          updatedInode.data(), updatedInode.size()) ||
        !state_->io.flush(state_->io.context)) {
        if (error) *error = QStringLiteral("Cannot write the JFS inline directory root.");
        return false;
    }
    for (const JfsBlockRange& range : oldDirectoryBlocks)
        if (!freeBlocks(range, error)) return false;
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::renameInlineEntry(const QByteArray& entryPathUtf8,
        const QByteArray& newNameUtf8, QString* error) {
    if (!state_ || entryPathUtf8.contains('\0') || newNameUtf8.contains('\0')) {
        if (error) *error = QStringLiteral("The JFS update is inactive or the path is invalid.");
        return false;
    }
    QString path = QString::fromUtf8(entryPathUtf8.constData(), entryPathUtf8.size());
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const int separator = path.lastIndexOf(QLatin1Char('/'));
    const QByteArray parent = separator < 0 ? QByteArray()
        : path.left(separator).toUtf8();
    const QByteArray oldName = path.mid(separator + 1).toUtf8();
    const QString newName = QString::fromUtf8(newNameUtf8.constData(), newNameUtf8.size());
    if (oldName.isEmpty() || newName.isEmpty() || newName.toUtf8() != newNameUtf8 ||
        newName == QLatin1String(".") || newName == QLatin1String("..") ||
        newName.contains(QLatin1Char('/')) || newName.contains(QLatin1Char('\\'))) {
        if (error) *error = QStringLiteral("The JFS entry name is invalid.");
        return false;
    }
    std::vector<JfsDirectoryEntry> entries;
    if (!listDirectory(parent, &entries, error)) return false;
    const Qt::CaseSensitivity sensitivity = state_->info.os2CaseInsensitive
        ? Qt::CaseInsensitive : Qt::CaseSensitive;
    std::size_t match = entries.size();
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const QString candidate = QString::fromUtf8(entries[i].nameUtf8.c_str());
        if (QString::compare(candidate, QString::fromUtf8(oldName), sensitivity) == 0)
            match = i;
        if (QString::compare(candidate, newName, sensitivity) == 0 &&
            QString::compare(candidate, QString::fromUtf8(oldName), sensitivity) != 0) {
            if (error) *error = QStringLiteral("The destination JFS name already exists.");
            return false;
        }
    }
    if (match == entries.size()) {
        if (error) *error = QStringLiteral("The JFS entry to rename was not found.");
        return false;
    }
    entries[match].nameUtf8 = newName.toUtf8().toStdString();
    return rewriteDirectory(parent, entries, error);
}

bool JfsVolumeUpdate::createEmptyFile(const QByteArray& entryPathUtf8,
                                      QString* error) {
    if (!state_ || !state_->io.write || !state_->io.flush ||
        entryPathUtf8.contains('\0')) {
        if (error) *error = QStringLiteral("The JFS update is inactive or the path is invalid.");
        return false;
    }
    QString path = QString::fromUtf8(entryPathUtf8.constData(), entryPathUtf8.size());
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const int separator = path.lastIndexOf(QLatin1Char('/'));
    const QByteArray parent = separator < 0 ? QByteArray()
        : path.left(separator).toUtf8();
    const QString name = path.mid(separator + 1);
    const int rawSlash = qMax(entryPathUtf8.lastIndexOf('/'),
                              entryPathUtf8.lastIndexOf('\\'));
    const QByteArray rawName = entryPathUtf8.mid(rawSlash + 1);
    if (name.isEmpty() || name == QLatin1String(".") ||
        name == QLatin1String("..") || name.contains(QLatin1Char('/')) ||
        name.contains(QLatin1Char('\\')) || name.toUtf8() != rawName) {
        if (error) *error = QStringLiteral("The JFS file name is invalid.");
        return false;
    }
    std::vector<JfsDirectoryEntry> entries;
    if (!listDirectory(parent, &entries, error)) return false;
    const Qt::CaseSensitivity sensitivity = state_->info.os2CaseInsensitive
        ? Qt::CaseInsensitive : Qt::CaseSensitive;
    for (const JfsDirectoryEntry& entry : entries) {
        if (QString::compare(QString::fromUtf8(entry.nameUtf8.c_str()), name,
                             sensitivity) == 0) {
            if (error) *error = QStringLiteral("The JFS destination already exists.");
            return false;
        }
    }

    JfsInode parentInode = readFilesetInode(state_->io, state_->info.blockSize,
                                             state_->inodeMap, kRootInode);
    QStringList parentComponents;
    QString parentComponent;
    const QString parentPath = QString::fromUtf8(parent);
    for (QChar ch : parentPath) {
        if (ch == QLatin1Char('/')) {
            if (!parentComponent.isEmpty())
                parentComponents.push_back(parentComponent);
            parentComponent.clear();
        } else {
            parentComponent.append(ch);
        }
    }
    if (!parentComponent.isEmpty()) parentComponents.push_back(parentComponent);
    for (const QString& component : parentComponents) {
        if (component == QLatin1String(".")) continue;
        const std::vector<JfsDirectoryRecord> children = readDirectoryRecords(
            state_->io, state_->info.blockSize,
            (state_->info.flags & kJfsDirectoryIndexFlag) != 0, parentInode);
        bool found = false;
        for (const JfsDirectoryRecord& child : children) {
            if (QString::compare(QString::fromUtf8(child.nameUtf8), component,
                                 sensitivity) != 0) continue;
            parentInode = readFilesetInode(state_->io, state_->info.blockSize,
                                            state_->inodeMap, child.inode);
            found = parentInode.valid;
            break;
        }
        const bool isDirectory = (parentInode.mode & 0xF000U) == 0x4000U ||
            (state_->info.os2CaseInsensitive &&
             (parentInode.mode & kOs2DirectoryMode) != 0);
        if (!found || !isDirectory) {
            if (error) *error = QStringLiteral("The JFS file parent is not a directory.");
            return false;
        }
    }

    std::uint32_t inodeNumber = 0;
    if (!allocateInode(&inodeNumber, error)) return false;
    const auto releaseAllocatedInode = [this, inodeNumber](QString* operationError) {
        QString rollbackError;
        if (freeInode(inodeNumber, &rollbackError)) return;
        if (operationError) *operationError += QStringLiteral(" Rollback failed: %1")
            .arg(rollbackError);
    };
    const std::uint32_t relative = inodeNumber % kInodesPerIag;
    const std::uint32_t firstInode = inodeNumber - relative % kInodesPerExtent;
    JfsInode templateInode;
    for (std::uint32_t i = 0; i < kInodesPerExtent; ++i) {
        const std::uint32_t candidateNumber = firstInode + i;
        if (candidateNumber == inodeNumber) continue;
        const JfsInode candidate = readFilesetInode(state_->io,
            state_->info.blockSize, state_->inodeMap, candidateNumber);
        if (!candidate.valid || candidate.links == 0 ||
            (candidate.mode & 0xF000U) != 0x8000U ||
            candidate.size != 0 || readLe64(candidate.raw.data() + 32) != 0 ||
            !std::all_of(candidate.raw.begin() + 88, candidate.raw.begin() + 120,
                         [](std::uint8_t value) { return value == 0; }))
            continue;
        templateInode = candidate;
        break;
    }
    for (std::uint64_t iagNumber = 0;
         !templateInode.valid && iagNumber < state_->inodeMapInfo.iagCount;
         ++iagNumber) {
        std::array<std::uint8_t, kIagSize> iag = {};
        if (!readMappedBytes(state_->io, state_->info.blockSize,
                state_->inodeMap, (iagNumber + 1) * kIagSize,
                iag.data(), iag.size())) continue;
        for (std::uint32_t index = 0; index < kInodesPerIag; ++index) {
            const std::uint32_t word = readLe32(iag.data() + 2048 +
                std::size_t(index / 32) * 4);
            if (!(word & (0x80000000U >> (index % 32)))) continue;
            const std::uint32_t candidateNumber =
                static_cast<std::uint32_t>(iagNumber * kInodesPerIag + index);
            if (candidateNumber == inodeNumber) continue;
            const JfsInode candidate = readFilesetInode(state_->io,
                state_->info.blockSize, state_->inodeMap, candidateNumber);
            if (!candidate.valid || candidate.links == 0 ||
                (candidate.mode & 0xF000U) != 0x8000U ||
                candidate.size != 0 || readLe64(candidate.raw.data() + 32) != 0 ||
                !std::all_of(candidate.raw.begin() + 88, candidate.raw.begin() + 120,
                             [](std::uint8_t value) { return value == 0; }))
                continue;
            templateInode = candidate;
            break;
        }
    }
    const bool initializeFromParent = !templateInode.valid;
    if (initializeFromParent) templateInode = parentInode;
    std::array<std::uint8_t, kInodeSize> newInode = templateInode.raw;
    writeLe32(newInode.data() + 8, inodeNumber);
    writeLe32(newInode.data() + 12, readLe32(newInode.data() + 12) + 1);
    writeLe64(newInode.data() + 24, 0);
    writeLe64(newInode.data() + 32, 0);
    writeLe32(newInode.data() + 40, 1);
    if (initializeFromParent) {
        const std::uint32_t permissions = parentInode.mode & 0777U;
        const std::uint32_t mode = state_->info.os2CaseInsensitive
            ? (kOs2DirectoryMode | 0x8000U | 0666U) : (0x8000U | permissions);
        writeLe32(newInode.data() + 52, mode);
        std::memset(newInode.data() + 88, 0, 32);
    }
    std::memset(newInode.data() + 224, 0, 288);
    newInode[240] = kDxdIndex | kBtRoot | kBtLeaf;
    writeLe16(newInode.data() + 242, 2);
    writeLe16(newInode.data() + 244, 18);
    std::uint64_t inodeOffset = 0;
    if (!locateFilesetInode(state_->io, state_->info.blockSize,
            state_->inodeMap, inodeNumber, &inodeOffset) ||
        !state_->io.write(state_->io.context, static_cast<std::int64_t>(inodeOffset),
            newInode.data(), newInode.size()) || !state_->io.flush(state_->io.context)) {
        if (error) *error = QStringLiteral("Cannot initialize the new JFS inode.");
        releaseAllocatedInode(error);
        return false;
    }
    JfsDirectoryEntry created;
    created.nameUtf8 = name.toUtf8().toStdString();
    created.inode = inodeNumber;
    created.mode = readLe32(newInode.data() + 52);
    entries.push_back(created);
    if (!rewriteDirectory(parent, entries, error)) {
        releaseAllocatedInode(error);
        return false;
    }
    return true;
}

bool JfsVolumeUpdate::createDirectory(const QByteArray& entryPathUtf8,
                                      QString* error) {
    if (!state_ || !state_->io.write || !state_->io.flush ||
        entryPathUtf8.contains('\0')) {
        if (error) *error = QStringLiteral(
            "The JFS update is inactive or the path is invalid.");
        return false;
    }
    QString path = QString::fromUtf8(entryPathUtf8.constData(), entryPathUtf8.size());
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QStringList components;
    QString component;
    for (QChar ch : path) {
        if (ch == QLatin1Char('/')) {
            if (!component.isEmpty()) components.push_back(component);
            component.clear();
        } else {
            component.append(ch);
        }
    }
    if (!component.isEmpty()) components.push_back(component);
    if (components.isEmpty()) {
        if (error) *error = QStringLiteral("The JFS directory path is empty.");
        return false;
    }
    const QString name = components.takeLast();
    const QByteArray rawName = entryPathUtf8.mid(qMax(
        entryPathUtf8.lastIndexOf('/'), entryPathUtf8.lastIndexOf('\\')) + 1);
    if (name.isEmpty() || name == QLatin1String(".") ||
        name == QLatin1String("..") || name.contains(QLatin1Char('/')) ||
        name.contains(QLatin1Char('\\')) || name.toUtf8() != rawName ||
        name.size() > 255) {
        if (error) *error = QStringLiteral("The JFS directory name is invalid.");
        return false;
    }
    const QByteArray parentPath = components.join(QLatin1String("/")).toUtf8();
    std::vector<JfsDirectoryEntry> entries;
    if (!listDirectory(parentPath, &entries, error)) return false;
    const Qt::CaseSensitivity sensitivity = state_->info.os2CaseInsensitive
        ? Qt::CaseInsensitive : Qt::CaseSensitive;
    for (const JfsDirectoryEntry& entry : entries) {
        if (QString::compare(QString::fromUtf8(entry.nameUtf8.c_str()), name,
                             sensitivity) == 0) {
            if (error) *error = QStringLiteral("The JFS destination already exists.");
            return false;
        }
    }

    JfsInode parent = readFilesetInode(state_->io, state_->info.blockSize,
                                      state_->inodeMap, kRootInode);
    for (const QString& part : components) {
        const bool parentIsDirectory = (parent.mode & 0xF000U) == 0x4000U ||
            (state_->info.os2CaseInsensitive &&
             (parent.mode & kOs2DirectoryMode) != 0);
        if (!parent.valid || !parentIsDirectory) {
            if (error) *error = QStringLiteral(
                "A JFS parent path component is not a directory.");
            return false;
        }
        bool found = false;
        for (const JfsDirectoryRecord& record : readDirectoryRecords(
                state_->io, state_->info.blockSize,
                (state_->info.flags & kJfsDirectoryIndexFlag) != 0, parent)) {
            if (QString::compare(QString::fromUtf8(record.nameUtf8), part,
                                 sensitivity) != 0) continue;
            parent = readFilesetInode(state_->io, state_->info.blockSize,
                                      state_->inodeMap, record.inode);
            found = parent.valid;
            break;
        }
        if (!found) {
            if (error) *error = QStringLiteral(
                "A JFS parent path component was not found.");
            return false;
        }
    }
    const bool parentIsDirectory = (parent.mode & 0xF000U) == 0x4000U ||
        (state_->info.os2CaseInsensitive &&
         (parent.mode & kOs2DirectoryMode) != 0);
    if (!parent.valid || !parentIsDirectory ||
        parent.links == (std::numeric_limits<std::uint32_t>::max)()) {
        if (error) *error = QStringLiteral("The JFS parent directory is invalid.");
        return false;
    }

    std::uint32_t inodeNumber = 0;
    if (!allocateInode(&inodeNumber, error)) return false;
    const std::uint32_t relative = inodeNumber % kInodesPerIag;
    const std::uint32_t firstInode = inodeNumber - relative % kInodesPerExtent;
    JfsInode templateInode;
    for (std::uint32_t i = 0; i < kInodesPerExtent; ++i) {
        const std::uint32_t candidateNumber = firstInode + i;
        if (candidateNumber == inodeNumber) continue;
        const JfsInode candidate = readFilesetInode(state_->io,
            state_->info.blockSize, state_->inodeMap, candidateNumber);
        const bool candidateDirectory = (candidate.mode & 0xF000U) == 0x4000U ||
            (state_->info.os2CaseInsensitive &&
             (candidate.mode & kOs2DirectoryMode) != 0);
        if (candidate.valid && candidateDirectory) {
            templateInode = candidate;
            break;
        }
    }
    if (!templateInode.valid) templateInode = parent;

    std::array<std::uint8_t, kInodeSize> newInode = templateInode.raw;
    writeLe32(newInode.data() + 8, inodeNumber);
    writeLe32(newInode.data() + 12, readLe32(newInode.data() + 12) + 1);
    writeLe64(newInode.data() + 24, 288);
    writeLe64(newInode.data() + 32, 0);
    writeLe32(newInode.data() + 40, 2);
    const std::uint32_t permissions = parent.mode & 07777U;
    const std::uint32_t mode = state_->info.os2CaseInsensitive
        ? (permissions | kOs2DirectoryMode) : (permissions | 0x4000U);
    writeLe32(newInode.data() + 52, mode);
    std::memset(newInode.data() + 88, 0, 32);
    std::memset(newInode.data() + 224, 0, 288);
    std::uint8_t* root = newInode.data() + 224;
    root[16] = (parent.raw[240] & 0x80U) | kBtRoot | kBtLeaf;
    root[17] = 2;
    root[18] = 6;
    root[19] = 3;
    root[20] = 9;
    root[24] = 1;
    root[25] = 2;
    writeLe32(root + 32, inodeNumber);
    root[36] = static_cast<std::uint8_t>(-1);
    root[37] = 1;
    writeLe16(root + 38, '.');
    writeLe32(root + 64, parent.number);
    root[68] = static_cast<std::uint8_t>(-1);
    root[69] = 2;
    writeLe16(root + 70, '.');
    writeLe16(root + 72, '.');
    std::uint64_t inodeOffset = 0;
    if (!locateFilesetInode(state_->io, state_->info.blockSize,
            state_->inodeMap, inodeNumber, &inodeOffset) ||
        !state_->io.write(state_->io.context, static_cast<std::int64_t>(inodeOffset),
                          newInode.data(), newInode.size()) ||
        !state_->io.flush(state_->io.context)) {
        if (error) *error = QStringLiteral("Cannot initialize the JFS directory inode.");
        QString rollbackError;
        freeInode(inodeNumber, &rollbackError);
        return false;
    }
    JfsDirectoryEntry created;
    created.nameUtf8 = name.toUtf8().toStdString();
    created.inode = inodeNumber;
    created.mode = mode;
    created.directory = true;
    entries.push_back(created);
    if (!rewriteDirectory(parentPath, entries, error)) {
        QString rollbackError;
        if (!freeInode(inodeNumber, &rollbackError) && error)
            *error += QStringLiteral(" Rollback failed: %1").arg(rollbackError);
        return false;
    }
    parent = readFilesetInode(state_->io, state_->info.blockSize,
                              state_->inodeMap, parent.number);
    if (!parent.valid || parent.links ==
            (std::numeric_limits<std::uint32_t>::max)()) {
        if (error) *error = QStringLiteral(
            "The JFS parent directory link count cannot be updated.");
        return false;
    }
    writeLe32(parent.raw.data() + 40, parent.links + 1);
    if (!locateFilesetInode(state_->io, state_->info.blockSize,
            state_->inodeMap, parent.number, &inodeOffset) ||
        !state_->io.write(state_->io.context, static_cast<std::int64_t>(inodeOffset),
                          parent.raw.data(), parent.raw.size()) ||
        !state_->io.flush(state_->io.context)) {
        if (error) *error = QStringLiteral(
            "Cannot update the JFS parent directory link count.");
        return false;
    }
    if (error) error->clear();
    return true;
}

bool JfsVolumeUpdate::removeInlineEntry(const QByteArray& entryPathUtf8,
                                        bool recursive, QString* error) {
    if (!state_ || entryPathUtf8.contains('\0')) {
        if (error) *error = QStringLiteral("The JFS update is inactive or the path is invalid.");
        return false;
    }
    QString path = QString::fromUtf8(entryPathUtf8.constData(), entryPathUtf8.size());
    path.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const int separator = path.lastIndexOf(QLatin1Char('/'));
    const QByteArray parent = separator < 0 ? QByteArray()
        : path.left(separator).toUtf8();
    const QByteArray fullPath = path.toUtf8();
    const QString name = path.mid(separator + 1);
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")) {
        if (error) *error = QStringLiteral("The JFS entry path is invalid.");
        return false;
    }
    std::vector<JfsDirectoryEntry> entries;
    if (!listDirectory(parent, &entries, error)) return false;
    const Qt::CaseSensitivity sensitivity = state_->info.os2CaseInsensitive
        ? Qt::CaseInsensitive : Qt::CaseSensitive;
    std::size_t match = entries.size();
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (QString::compare(QString::fromUtf8(entries[i].nameUtf8.c_str()),
                             name, sensitivity) == 0) {
            match = i;
            break;
        }
    }
    if (match == entries.size()) {
        if (error) *error = QStringLiteral("The JFS entry to remove was not found.");
        return false;
    }
    JfsInode inode = readFilesetInode(state_->io, state_->info.blockSize,
        state_->inodeMap, entries[match].inode);
    if (!inode.valid) {
        if (error) *error = QStringLiteral("The JFS entry inode is invalid.");
        return false;
    }
    const bool isDirectory = (inode.mode & 0xF000U) == 0x4000U ||
        (state_->info.os2CaseInsensitive &&
         (inode.mode & kOs2DirectoryMode) != 0);
    if (!isDirectory && ((inode.mode & 0xF000U) != 0x8000U || inode.links != 1)) {
        if (error) *error = QStringLiteral(
            "Only an unshared regular JFS file can be removed by this operation.");
        return false;
    }
    std::vector<JfsBlockRange> allocations;
    if (isDirectory) {
        std::vector<JfsDirectoryEntry> children;
        if (!listDirectory(fullPath, &children, error)) return false;
        if (!children.empty()) {
            if (!recursive) {
                if (error) *error = QStringLiteral(
                    "A non-empty JFS directory requires recursive deletion.");
                return false;
            }
            for (const JfsDirectoryEntry& child : children) {
                const QByteArray childPath = fullPath + QByteArray("/") +
                    QByteArray::fromStdString(child.nameUtf8);
                if (!removeInlineEntry(childPath, true, error)) return false;
            }
            if (!listDirectory(parent, &entries, error)) return false;
            match = entries.size();
            for (std::size_t i = 0; i < entries.size(); ++i) {
                if (QString::compare(QString::fromUtf8(
                        entries[i].nameUtf8.c_str()), name, sensitivity) == 0) {
                    match = i;
                    break;
                }
            }
            if (match == entries.size()) {
                if (error) *error = QStringLiteral(
                    "The JFS directory disappeared during recursive deletion.");
                return false;
            }
            inode = readFilesetInode(state_->io, state_->info.blockSize,
                                     state_->inodeMap, entries[match].inode);
            if (!inode.valid) {
                if (error) *error = QStringLiteral(
                    "The JFS directory inode became invalid during recursive deletion.");
                return false;
            }
        }
        std::vector<std::uint8_t> root(inode.raw.begin() + 224,
                                       inode.raw.end());
        std::set<std::uint64_t> visited;
        if (!collectDtreeBlocks(state_->io, state_->info.blockSize, root, true,
                                &allocations, &visited, 0)) {
            if (error) *error = QStringLiteral(
                "The JFS directory tree is unreadable.");
            return false;
        }
    } else {
        const std::vector<JfsExtent> extents = inodeExtents(state_->io,
            state_->info.blockSize, inode);
        if (inode.size && extents.empty()) {
            if (error) *error = QStringLiteral("The JFS file extents are unreadable.");
            return false;
        }
        std::set<std::uint64_t> visited;
        if (!collectXtreePages(state_->io, state_->info.blockSize,
                inode.raw.data() + 224, inode.raw.size() - 224, true,
                &allocations, &visited, 0)) {
            if (error) *error = QStringLiteral("The JFS file extent tree is unreadable.");
            return false;
        }
        for (const JfsExtent& extent : extents) {
            if (!extent.blockCount || (extent.flags & 0x10U) ||
                extent.physicalBlock > state_->blockMapInfo.blockCount ||
                extent.blockCount > state_->blockMapInfo.blockCount - extent.physicalBlock) {
                if (error) *error = QStringLiteral(
                    "The JFS file has an invalid or shared extent.");
                return false;
            }
            JfsBlockRange range;
            range.startBlock = extent.physicalBlock;
            range.blockCount = extent.blockCount;
            allocations.push_back(range);
        }
    }
    std::sort(allocations.begin(), allocations.end(),
        [](const JfsBlockRange& left, const JfsBlockRange& right) {
            return left.startBlock < right.startBlock;
        });
    for (std::size_t i = 1; i < allocations.size(); ++i) {
        if (allocations[i - 1].startBlock + allocations[i - 1].blockCount >
            allocations[i].startBlock) {
            if (error) *error = QStringLiteral("The JFS file allocations overlap.");
            return false;
        }
    }
    entries.erase(entries.begin() + static_cast<std::ptrdiff_t>(match));
    if (!rewriteDirectory(parent, entries, error)) return false;
    if (isDirectory) {
        JfsInode parentInode = readFilesetInode(state_->io, state_->info.blockSize,
                                                state_->inodeMap, kRootInode);
        QString parentText = QString::fromUtf8(parent.constData(), parent.size());
        QStringList parentParts = parentText.split(QLatin1Char('/'),
                                                   Qt::SkipEmptyParts);
        for (const QString& part : parentParts) {
            bool found = false;
            for (const JfsDirectoryRecord& record : readDirectoryRecords(
                    state_->io, state_->info.blockSize,
                    (state_->info.flags & kJfsDirectoryIndexFlag) != 0,
                    parentInode)) {
                if (QString::compare(QString::fromUtf8(record.nameUtf8), part,
                                     sensitivity) != 0) continue;
                parentInode = readFilesetInode(state_->io, state_->info.blockSize,
                                               state_->inodeMap, record.inode);
                found = parentInode.valid;
                break;
            }
            if (!found) {
                if (error) *error = QStringLiteral(
                    "The JFS parent directory could not be resolved after deletion.");
                return false;
            }
        }
        if (parentInode.links <= 1) {
            if (error) *error = QStringLiteral(
                "The JFS parent directory link count is invalid.");
            return false;
        }
        writeLe32(parentInode.raw.data() + 40, parentInode.links - 1);
        std::uint64_t parentOffset = 0;
        if (!locateFilesetInode(state_->io, state_->info.blockSize,
                state_->inodeMap, parentInode.number, &parentOffset) ||
            !state_->io.write(state_->io.context,
                static_cast<std::int64_t>(parentOffset), parentInode.raw.data(),
                parentInode.raw.size()) || !state_->io.flush(state_->io.context)) {
            if (error) *error = QStringLiteral(
                "Cannot update the JFS parent directory link count.");
            return false;
        }
    }
    for (const JfsBlockRange& range : allocations)
        if (!freeBlocks(range, error)) return false;
    return freeInode(inode.number, error);
}

bool JfsVolumeUpdate::listDirectory(
        const QByteArray& path, std::vector<JfsDirectoryEntry>* entries,
        QString* error) const {
    if (entries) entries->clear();
    if (!state_ || !entries || path.contains('\0')) {
        if (error) *error = QStringLiteral("The JFS update is inactive or the path is invalid.");
        return false;
    }
    QString normalized = QString::fromUtf8(path.constData(), path.size());
    normalized.replace(QLatin1Char('\\'), QLatin1Char('/'));
    QStringList components;
    QString component;
    for (QChar ch : normalized) {
        if (ch == QLatin1Char('/')) {
            if (!component.isEmpty()) components.push_back(component);
            component.clear();
        } else {
            component.append(ch);
        }
    }
    if (!component.isEmpty()) components.push_back(component);

    JfsInode directory = readFilesetInode(state_->io, state_->info.blockSize,
                                          state_->inodeMap, kRootInode);
    const bool caseInsensitive = state_->info.os2CaseInsensitive;
    const bool indexed = (state_->info.flags & kJfsDirectoryIndexFlag) != 0;
    for (const QString& name : components) {
        if (name == QLatin1String(".")) continue;
        if (name == QLatin1String("..")) {
            if (error) *error = QStringLiteral("Parent traversal is not a valid JFS writer path.");
            return false;
        }
        const bool directoryMode = (directory.mode & 0xF000U) == 0x4000U ||
            (caseInsensitive && (directory.mode & kOs2DirectoryMode) != 0);
        if (!directory.valid || !directoryMode) {
            if (error) *error = QStringLiteral("A JFS path component is not a directory.");
            return false;
        }
        const std::vector<JfsDirectoryRecord> records = readDirectoryRecords(
            state_->io, state_->info.blockSize, indexed, directory);
        bool found = false;
        for (const JfsDirectoryRecord& record : records) {
            const QString existing = QString::fromUtf8(record.nameUtf8);
            const Qt::CaseSensitivity sensitivity = caseInsensitive
                ? Qt::CaseInsensitive : Qt::CaseSensitive;
            if (QString::compare(existing, name, sensitivity) != 0) continue;
            directory = readFilesetInode(state_->io, state_->info.blockSize,
                                         state_->inodeMap, record.inode);
            found = directory.valid;
            break;
        }
        if (!found) {
            if (error) *error = QStringLiteral("A JFS path component was not found.");
            return false;
        }
    }
    const bool directoryMode = (directory.mode & 0xF000U) == 0x4000U ||
        (caseInsensitive && (directory.mode & kOs2DirectoryMode) != 0);
    if (!directory.valid || !directoryMode) {
        if (error) *error = QStringLiteral("The requested JFS path is not a directory.");
        return false;
    }
    const std::vector<JfsDirectoryRecord> records = readDirectoryRecords(
        state_->io, state_->info.blockSize, indexed, directory);
    for (const JfsDirectoryRecord& record : records) {
        const JfsInode inode = readFilesetInode(state_->io, state_->info.blockSize,
                                                state_->inodeMap, record.inode);
        if (!inode.valid) continue;
        const bool childDirectory = (inode.mode & 0xF000U) == 0x4000U ||
            (caseInsensitive && (inode.mode & kOs2DirectoryMode) != 0);
        const std::uint32_t type = inode.mode & 0xF000U;
        if (!childDirectory && type != 0x8000U && type != 0xA000U) continue;
        JfsDirectoryEntry entry;
        entry.nameUtf8 = record.nameUtf8.toStdString();
        entry.inode = record.inode;
        entry.mode = inode.mode;
        entry.size = inode.size;
        entry.directory = childDirectory;
        entries->push_back(entry);
    }
    if (error) error->clear();
    return true;
}

void JfsVolumeUpdate::abort() {
    state_.reset();
}

bool JfsVolumeUpdate::active() const {
    return state_ != nullptr;
}

}  // namespace writer
}  // namespace peare

#include "ReFsReader.h"

#include <algorithm>
#include <cstring>
#include <limits>

#include <QString>

namespace peare {
namespace fs {
namespace {

const std::size_t kMaxTreeRows = 1u << 20;
const std::uint64_t kInvalidLcn = std::numeric_limits<std::uint64_t>::max();

std::vector<std::uint64_t> referenceSlots(const std::uint8_t* data, std::size_t size)
{
    std::vector<std::uint64_t> refs;
    if (!data || size < 32) return refs;
    for (std::size_t i = 0; i < 4; ++i) {
        std::uint64_t value = 0;
        for (std::size_t j = 0; j < 8; ++j)
            value |= std::uint64_t(data[i * 8 + j]) << (j * 8);
        if (value && value != kInvalidLcn) refs.push_back(value);
    }
    return refs;
}

std::vector<std::string> splitPath(const std::string& path)
{
    std::vector<std::string> result;
    std::size_t at = 0;
    while (at < path.size()) {
        while (at < path.size() && (path[at] == '/' || path[at] == '\\')) ++at;
        if (at == path.size()) break;
        const std::size_t end = path.find_first_of("/\\", at);
        const std::string item = path.substr(at, end == std::string::npos ? end : end - at);
        if (item == "..") return std::vector<std::string>();
        if (!item.empty() && item != ".") result.push_back(item);
        if (end == std::string::npos) break;
        at = end + 1;
    }
    return result;
}

std::string utf16Name(const std::uint8_t* data, std::size_t size)
{
    if (!data || size % 2) return std::string();
    std::vector<ushort> text(size / 2);
    for (std::size_t i = 0; i < text.size(); ++i)
        text[i] = ushort(data[i * 2] | (std::uint16_t(data[i * 2 + 1]) << 8));
    return QString::fromUtf16(text.data(), int(text.size())).toUtf8().toStdString();
}

std::uint32_t containerShift(std::uint32_t count)
{
    std::uint32_t shift = 0;
    while ((std::uint64_t(1) << shift) < count && shift < 63) ++shift;
    return shift + 1;
}

}  // namespace

ReFsReader::ReFsReader(ByteStorePtr image) : image_(std::move(image))
{
    parse();
}

std::uint16_t ReFsReader::u16(const std::uint8_t* p) const
{
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t ReFsReader::u32(const std::uint8_t* p) const
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t ReFsReader::u64(const std::uint8_t* p) const
{
    return std::uint64_t(u32(p)) | (std::uint64_t(u32(p + 4)) << 32);
}

bool ReFsReader::hasPrefix(const std::uint8_t* data, std::size_t size)
{
    return data && size >= 0x2a && std::memcmp(data + 3, "ReFS", 4) == 0 &&
           std::memcmp(data + 0x10, "FSRS", 4) == 0 &&
           data[0x28] == 3 && data[0x29] == 4;
}

bool ReFsReader::hasHeader(const ByteStorePtr& image)
{
    std::uint8_t prefix[0x200];
    return image && image->capacity() >= std::int64_t(sizeof(prefix)) &&
           image->readExactlyChecked(0, prefix, sizeof(prefix)) && hasPrefix(prefix, sizeof(prefix));
}

std::string ReFsReader::friendlyName() const
{
    return "Microsoft ReFS 3.4";
}

void ReFsReader::parse()
{
    if (!image_ || image_->capacity() < 0x200) {
        error_ = "Truncated ReFS boot sector";
        return;
    }
    std::vector<std::uint8_t> boot(0x200);
    if (!image_->readExactlyChecked(0, boot.data(), int(boot.size())) ||
        std::memcmp(boot.data() + 3, "ReFS", 4) != 0 ||
        std::memcmp(boot.data() + 0x10, "FSRS", 4) != 0) {
        error_ = "Not a ReFS volume";
        return;
    }
    const std::uint32_t bytesPerSector = u32(boot.data() + 0x20);
    const std::uint32_t sectorsPerCluster = u32(boot.data() + 0x24);
    majorVersion_ = boot[0x28];
    minorVersion_ = boot[0x29];
    if (majorVersion_ != 3 || minorVersion_ != 4) {
        error_ = "Only ReFS 3.4 is supported";
        return;
    }
    if (bytesPerSector < 512 || bytesPerSector > 4096 ||
        sectorsPerCluster == 0 || (sectorsPerCluster & (sectorsPerCluster - 1)) ||
        bytesPerSector > std::numeric_limits<std::uint32_t>::max() / sectorsPerCluster) {
        error_ = "Invalid ReFS sector or cluster geometry";
        return;
    }
    clusterSize_ = bytesPerSector * sectorsPerCluster;
    const std::uint64_t sectors = u64(boot.data() + 0x18);
    if (!sectors || sectors > std::uint64_t(image_->capacity()) / bytesPerSector) {
        error_ = "ReFS volume extends beyond the available image";
        return;
    }
    volumeClusters_ = sectors / sectorsPerCluster;
    const std::uint64_t bytesPerContainer = u64(boot.data() + 0x40);
    if (bytesPerContainer < clusterSize_ || bytesPerContainer % clusterSize_ ||
        bytesPerContainer / clusterSize_ > std::numeric_limits<std::uint32_t>::max()) {
        error_ = "Unsupported ReFS container geometry";
        return;
    }
    clustersPerContainer_ = std::uint32_t(bytesPerContainer / clusterSize_);
    if (clustersPerContainer_ & (clustersPerContainer_ - 1u)) {
        error_ = "Unsupported non-power-of-two ReFS container geometry";
        return;
    }

    std::vector<std::uint8_t> super;
    if (!readCluster(0x1e, &super) || super.size() < 0xc8 ||
        std::memcmp(super.data(), "SUPB", 4) != 0) {
        error_ = "ReFS superblock was not found";
        return;
    }
    const std::uint32_t refOffset = u32(super.data() + 0x70);
    const std::uint32_t refCount = u32(super.data() + 0x74);
    if (refCount == 0 || refCount > 8 || refOffset > super.size() ||
        std::uint64_t(refCount) * 8 > super.size() - refOffset) {
        error_ = "Invalid ReFS checkpoint list";
        return;
    }
    std::uint64_t chosenClock = 0;
    std::vector<std::uint8_t> checkpoint;
    for (std::uint32_t i = 0; i < refCount; ++i) {
        const std::uint64_t lcn = u64(super.data() + refOffset + i * 8);
        std::vector<std::uint8_t> candidate;
        if (!readCluster(lcn, &candidate) || candidate.size() < 0x98 ||
            std::memcmp(candidate.data(), "CHKP", 4) != 0) continue;
        const std::uint64_t clock = u64(candidate.data() + 0x60);
        if (checkpoint.empty() || clock > chosenClock) {
            chosenClock = clock;
            checkpoint.swap(candidate);
        }
    }
    if (checkpoint.empty()) {
        error_ = "No readable ReFS checkpoint";
        return;
    }
    const std::uint32_t rootCount = u32(checkpoint.data() + 0x90);
    const std::uint32_t rootTable = u32(checkpoint.data() + 0x94);
    const std::uint32_t refSize = u32(checkpoint.data() + 0x5c);
    if (rootCount != 13 || refSize != 104 || rootTable >= checkpoint.size() ||
        std::uint64_t(rootCount) * refSize > checkpoint.size() - rootTable) {
        error_ = "Unsupported ReFS 3.4 checkpoint root table";
        return;
    }
    std::vector<std::vector<std::uint64_t> > roots(rootCount);
    for (std::uint32_t i = 0; i < rootCount; ++i) {
        const std::size_t offset = rootTable + std::size_t(i) * refSize;
        roots[i] = referenceSlots(checkpoint.data() + offset, refSize);
    }
    if (roots[7].empty() || roots[0].empty()) {
        error_ = "ReFS checkpoint lacks required table roots";
        return;
    }

    std::vector<Row> containerRows;
    std::set<std::uint64_t> visited;
    if (!walkTree(roots[7], true, &containerRows, &visited, 0)) {
        error_ = "Invalid ReFS container table";
        return;
    }
    for (const Row& row : containerRows) {
        if (row.key.size() < 8 || row.value.size() < 0x60) continue;
        const std::uint64_t id = u64(row.key.data());
        const std::uint32_t flags = u32(row.value.data() + 0x14);
        const std::uint32_t count = u32(row.value.data() + 0x4c);
        const std::size_t fixed = 0x50;
        if (row.value[0x10] != 1 || flags & 0x0a || count != 1 ||
            row.value.size() < fixed + 16) continue;
        const std::size_t units = (row.value.size() - fixed) / 16;
        if ((row.value.size() - fixed) % 16 || units < count) continue;
        const std::size_t mapAt = fixed + (units - count) * 16;
        const std::uint64_t start = u64(row.value.data() + mapAt);
        const std::uint64_t length = u64(row.value.data() + mapAt + 8);
        if (start >= volumeClusters_ || length == 0 || length > volumeClusters_ - start) continue;
        containers_[id] = start;
    }
    if (containers_.empty()) {
        error_ = "ReFS container table contains no readable linear mappings";
        return;
    }

    visited.clear();
    std::vector<Row> objectRowsFound;
    if (!walkTree(roots[0], false, &objectRowsFound, &visited, 0)) {
        error_ = "Invalid ReFS object table";
        return;
    }
    for (const Row& row : objectRowsFound) {
        if (row.key.size() < 16 || row.value.size() < 0x48) continue;
        const std::uint64_t oid = u64(row.key.data() + 8);
        const std::uint32_t ref = u32(row.value.data() + 8);
        if (ref > row.value.size() || row.value.size() - ref < 0x28) continue;
        std::vector<std::uint64_t> objectRoot = referenceSlots(row.value.data() + ref + 8,
                                                               row.value.size() - ref - 8);
        if (!objectRoot.empty()) objects_[oid] = objectRoot;
    }
    if (objects_.find(rootOid_) == objects_.end()) {
        error_ = "ReFS root directory is absent from the object table";
        return;
    }
    std::vector<Entry> rootEntries;
    if (!directoryEntries(rootOid_, &rootEntries)) {
        error_ = "Unable to read the ReFS root directory";
        return;
    }
    valid_ = true;
}

bool ReFsReader::readCluster(std::uint64_t lcn, std::vector<std::uint8_t>* data) const
{
    if (!data || !clusterSize_ || lcn >= volumeClusters_ ||
        lcn > std::uint64_t(std::numeric_limits<std::int64_t>::max()) / clusterSize_) return false;
    const std::uint64_t offset = lcn * clusterSize_;
    if (offset > std::uint64_t(image_->capacity()) ||
        clusterSize_ > std::uint64_t(image_->capacity()) - offset) return false;
    data->resize(clusterSize_);
    return image_->readExactlyChecked(static_cast<std::int64_t>(offset), data->data(), int(clusterSize_));
}

bool ReFsReader::translate(std::uint64_t vlcn, std::uint64_t* plcn) const
{
    if (!plcn || !clustersPerContainer_) return false;
    const std::uint32_t shift = containerShift(clustersPerContainer_);
    if (!shift || (clustersPerContainer_ & (clustersPerContainer_ - 1u))) return false;
    const std::uint64_t id = vlcn >> shift;
    const auto found = containers_.find(id);
    if (found == containers_.end()) {
        if (!containers_.empty() && id < containers_.begin()->first && vlcn < volumeClusters_) {
            *plcn = vlcn;
            return true;
        }
        return false;
    }
    const std::uint64_t within = vlcn & (clustersPerContainer_ - 1u);
    if (within > std::numeric_limits<std::uint64_t>::max() - found->second) return false;
    *plcn = found->second + within;
    return *plcn < volumeClusters_;
}

bool ReFsReader::walkTree(const std::vector<std::uint64_t>& roots, bool physical,
                          std::vector<Row>* rows, std::set<std::uint64_t>* visited,
                          unsigned depth) const
{
    if (!rows || !visited || roots.empty() || depth > 64 || rows->size() > kMaxTreeRows) return false;
    std::vector<std::uint8_t> page;
    for (std::uint64_t address : roots) {
        std::uint64_t lcn = address;
        if (!physical && !translate(address, &lcn)) return false;
        if (!visited->insert(lcn).second) return false;
        std::vector<std::uint8_t> cluster;
        if (!readCluster(lcn, &cluster)) return false;
        page.insert(page.end(), cluster.begin(), cluster.end());
    }
    if (page.size() < 0x80 || std::memcmp(page.data(), "MSB+", 4) != 0) return false;
    const std::uint32_t headerOffset = u32(page.data() + 0x50);
    if (headerOffset > page.size() - 0x50 || page.size() - 0x50 - headerOffset < 40) return false;
    const std::size_t table = 0x50 + headerOffset;
    const bool inner = (u32(page.data() + table + 12) & 0x100u) != 0;
    const std::uint32_t start = u32(page.data() + table + 16);
    const std::uint32_t end = u32(page.data() + table + 32);
    if (start > end || end > page.size() - table || (end - start) % 4) return false;
    const std::size_t count = (end - start) / 4;
    if (count > kMaxTreeRows || rows->size() + count > kMaxTreeRows) return false;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint16_t indexOffset = u16(page.data() + table + start + i * 4);
        if (indexOffset > page.size() - table || page.size() - table - indexOffset < 2) return false;
        const std::size_t rowAt = table + indexOffset;
        if (rowAt > page.size() || page.size() - rowAt < 16) return false;
        const std::uint16_t keyOffset = u16(page.data() + rowAt + 4);
        const std::uint16_t keyLength = u16(page.data() + rowAt + 6);
        const std::uint16_t valueOffset = u16(page.data() + rowAt + 10);
        const std::uint16_t valueLength = u16(page.data() + rowAt + 12);
        if (keyOffset > page.size() - rowAt || keyLength > page.size() - rowAt - keyOffset ||
            valueOffset > page.size() - rowAt || valueLength > page.size() - rowAt - valueOffset)
            return false;
        Row row;
        row.key.assign(page.begin() + rowAt + keyOffset, page.begin() + rowAt + keyOffset + keyLength);
        row.value.assign(page.begin() + rowAt + valueOffset, page.begin() + rowAt + valueOffset + valueLength);
        if (!inner) {
            rows->push_back(std::move(row));
            continue;
        }
        const std::vector<std::uint64_t> children = referenceSlots(row.value.data(), row.value.size());
        if (children.empty() || !walkTree(children, physical, rows, visited, depth + 1)) return false;
    }
    return true;
}

bool ReFsReader::objectRows(std::uint64_t oid, std::vector<Row>* rows) const
{
    const auto found = objects_.find(oid);
    if (found == objects_.end()) return false;
    std::set<std::uint64_t> visited;
    rows->clear();
    return walkTree(found->second, false, rows, &visited, 0);
}

bool ReFsReader::inlineRows(const std::vector<std::uint8_t>& value,
                            std::vector<Row>* rows) const
{
    if (!rows || value.size() < 0xc0) return false;
    const std::uint32_t base = u32(value.data());
    if (base < 0x28 || base > value.size() || value.size() - base < 0x28) return false;
    const std::uint32_t first = u32(value.data() + base + 0x10);
    const std::uint32_t count = u32(value.data() + base + 0x14);
    const std::uint32_t end = u32(value.data() + base + 0x20);
    if (!count || count > 8192 || first >= end || (end - first) % 4 ||
        (end - first) / 4 != count || end > value.size() - base) return false;
    rows->clear();
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t index = base + first + i * 4;
        const std::size_t rowAt = base + u16(value.data() + index);
        if (rowAt > value.size() || value.size() - rowAt < 16) return false;
        const std::size_t keyOffset = u16(value.data() + rowAt + 4);
        const std::size_t keyLength = u16(value.data() + rowAt + 6);
        const std::size_t valueOffset = u16(value.data() + rowAt + 10);
        const std::size_t valueLength = u16(value.data() + rowAt + 12);
        if (keyOffset > value.size() - rowAt || keyLength > value.size() - rowAt - keyOffset ||
            valueOffset > value.size() - rowAt || valueLength > value.size() - rowAt - valueOffset)
            return false;
        Row row;
        row.key.assign(value.begin() + rowAt + keyOffset, value.begin() + rowAt + keyOffset + keyLength);
        row.value.assign(value.begin() + rowAt + valueOffset, value.begin() + rowAt + valueOffset + valueLength);
        rows->push_back(std::move(row));
    }
    return true;
}

bool ReFsReader::extentNode(const std::vector<std::uint8_t>& bytes, std::size_t base,
                            std::vector<Extent>* extents,
                            std::set<std::uint64_t>* visited, unsigned depth) const
{
    if (!extents || !visited || depth > 32 || base > bytes.size() || bytes.size() - base < 0x28 ||
        u32(bytes.data() + base) != 0x28) return false;
    const std::uint32_t first = u32(bytes.data() + base + 0x10);
    const std::uint32_t count = u32(bytes.data() + base + 0x14);
    const std::uint32_t end = u32(bytes.data() + base + 0x20);
    const std::uint8_t level = bytes[base + 0x0c];
    if (count > kMaxTreeRows || first > end || (end - first) % 4 ||
        (end - first) / 4 != count || end > bytes.size() - base) return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t rowAt = base + u16(bytes.data() + base + first + i * 4);
        if (rowAt > bytes.size() || bytes.size() - rowAt < (level ? 16 : 24)) return false;
        if (!level) {
            const std::uint64_t vlcn = u64(bytes.data() + rowAt);
            const std::uint32_t flags = u32(bytes.data() + rowAt + 8);
            const std::uint64_t fileCluster = u64(bytes.data() + rowAt + 12);
            const std::uint32_t clusters = u32(bytes.data() + rowAt + 20);
            if (!clusters || extents->size() >= kMaxTreeRows) return false;
            extents->push_back(Extent{fileCluster, vlcn, clusters, (flags & 0x20u) != 0});
            continue;
        }
        const std::uint16_t childOffset = u16(bytes.data() + rowAt + 10);
        const std::uint16_t childLength = u16(bytes.data() + rowAt + 12);
        if (childLength < 32 || childOffset > bytes.size() - rowAt ||
            childLength > bytes.size() - rowAt - childOffset) return false;
        const std::vector<std::uint64_t> child = referenceSlots(bytes.data() + rowAt + childOffset, childLength);
        if (child.empty()) return false;
        for (std::uint64_t address : child) {
            std::uint64_t lcn = 0;
            if (!translate(address, &lcn) || !visited->insert(lcn).second) return false;
            std::vector<std::uint8_t> page;
            if (!readCluster(lcn, &page) || page.size() < 0x54 ||
                std::memcmp(page.data(), "MSB+", 4) != 0) return false;
            const std::uint32_t tableOffset = u32(page.data() + 0x50);
            if (tableOffset > page.size() - 0x50 || !extentNode(page, 0x50 + tableOffset, extents,
                                                                 visited, depth + 1)) return false;
        }
    }
    return true;
}

bool ReFsReader::streamExtents(const std::vector<std::uint8_t>& value,
                               std::vector<Extent>* extents, std::uint64_t* size) const
{
    if (!extents || !size || value.size() < 0xa8 || u32(value.data()) != 0x88 ||
        u32(value.data() + 4) != 0x00010028u) return false;
    const std::uint64_t allocated = u64(value.data() + 0x34);
    *size = u64(value.data() + 0x3c);
    if (*size > allocated || allocated % clusterSize_) return false;
    extents->clear();
    std::set<std::uint64_t> visited;
    if (!extentNode(value, 0x88, extents, &visited, 0)) return false;
    std::sort(extents->begin(), extents->end(), [](const Extent& a, const Extent& b) {
        return a.fileCluster < b.fileCluster;
    });
    std::uint64_t next = 0;
    std::uint64_t total = 0;
    for (const Extent& extent : *extents) {
        if (extent.fileCluster != next || extent.count > std::numeric_limits<std::uint64_t>::max() - next)
            return false;
        if (!extent.hole) {
            std::uint64_t physical = 0;
            if (!translate(extent.volumeCluster, &physical) ||
                extent.count > volumeClusters_ - physical) return false;
        }
        next += extent.count;
        if (extent.count > std::numeric_limits<std::uint64_t>::max() - total) return false;
        total += extent.count;
    }
    return total == allocated / clusterSize_ && *size <= next * clusterSize_;
}

bool ReFsReader::directoryEntries(std::uint64_t oid, std::vector<Entry>* entries) const
{
    if (!entries) return false;
    std::vector<Row> rows;
    if (!objectRows(oid, &rows)) return false;
    entries->clear();
    for (const Row& row : rows) {
        if (row.key.size() < 4 || u16(row.key.data()) != 0x30 || row.key.size() <= 4) continue;
        const std::string name = utf16Name(row.key.data() + 4, row.key.size() - 4);
        if (name.empty() || name == "." || name == ".." ||
            name.find('/') != std::string::npos || name.find('\\') != std::string::npos) return false;
        if (row.value.size() < 0x48) return false;
        const std::uint64_t ordinal = u64(row.value.data());
        const std::uint64_t target = u64(row.value.data() + 8);
        bool directory = false;
        std::uint64_t size = 0;
        if (row.value.size() <= 84) {
            directory = (u32(row.value.data() + 0x40) & 0x10000000u) != 0;
            size = u64(row.value.data() + 0x38);
        } else {
            if (row.value.size() < 0x4c) return false;
            const std::uint32_t attributes = u32(row.value.data() + 0x48);
            std::vector<Row> attributesRows;
            if (!inlineRows(row.value, &attributesRows)) return false;
            bool foundData = false;
            for (const Row& attribute : attributesRows) {
                if (attribute.key.size() != 14 || u32(attribute.key.data() + 8) != 0x80 ||
                    u16(attribute.key.data() + 12) != 0) continue;
                std::vector<Extent> extents;
                if (streamExtents(attribute.value, &extents, &size)) {
                    foundData = true;
                    break;
                }
            }
            if (!foundData && !(attributes & 0x10000000u)) return false;
        }
        Entry entry;
        entry.name = name;
        entry.directory = directory;
        entry.oid = directory ? target : 0;
        entry.ordinal = ordinal;
        entry.homeOid = directory ? 0 : target;
        entry.size = size;
        entry.value = row.value;
        if (directory && objects_.find(target) == objects_.end()) return false;
        entries->push_back(std::move(entry));
    }
    return true;
}

std::vector<std::string> ReFsReader::pathParts(const std::string& path) const
{
    return splitPath(path);
}

bool ReFsReader::findDirectory(const std::string& path, std::uint64_t* oid) const
{
    if (!oid) return false;
    const std::vector<std::string> parts = pathParts(path);
    if (!path.empty() && parts.empty()) return false;
    std::uint64_t current = rootOid_;
    for (const std::string& part : parts) {
        std::vector<Entry> entries;
        if (!directoryEntries(current, &entries)) return false;
        const auto found = std::find_if(entries.begin(), entries.end(), [&part](const Entry& entry) {
            return entry.name == part;
        });
        if (found == entries.end() || !found->directory) return false;
        current = found->oid;
    }
    *oid = current;
    return true;
}

bool ReFsReader::findFile(const std::string& path, Entry* entry) const
{
    const std::vector<std::string> parts = pathParts(path);
    if (!entry || parts.empty()) return false;
    std::string parent;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
        if (!parent.empty()) parent += '/';
        parent += parts[i];
    }
    std::uint64_t oid = 0;
    std::vector<Entry> entries;
    if (!findDirectory(parent, &oid) || !directoryEntries(oid, &entries)) return false;
    const auto found = std::find_if(entries.begin(), entries.end(), [&parts](const Entry& candidate) {
        return candidate.name == parts.back();
    });
    if (found == entries.end() || found->directory) return false;
    *entry = *found;
    return true;
}

std::vector<DiscEntry> ReFsReader::list(const std::string& path) const
{
    std::vector<DiscEntry> result;
    std::uint64_t oid = 0;
    std::vector<Entry> entries;
    if (!valid_ || !findDirectory(path, &oid) || !directoryEntries(oid, &entries)) return result;
    for (const Entry& entry : entries)
        result.push_back(DiscEntry(entry.name, entry.directory,
                                   entry.directory ? 0 : static_cast<std::int64_t>(entry.size)));
    return result;
}

ByteStorePtr ReFsReader::openFile(const std::string& path) const
{
    Entry entry;
    if (!valid_ || !findFile(path, &entry) || entry.size > std::uint64_t(std::numeric_limits<std::int64_t>::max()))
        return ByteStorePtr();
    std::vector<Row> attrs;
    if (!inlineRows(entry.value, &attrs)) {
        if (!entry.homeOid) return ByteStorePtr();
        std::vector<Row> homeRows;
        if (!objectRows(entry.homeOid, &homeRows)) return ByteStorePtr();
        const auto backing = std::find_if(homeRows.begin(), homeRows.end(), [&entry, this](const Row& row) {
            return row.key.size() >= 16 && u16(row.key.data()) == 0x40 &&
                   u64(row.key.data() + 8) == entry.ordinal;
        });
        if (backing == homeRows.end() || !inlineRows(backing->value, &attrs)) return ByteStorePtr();
    }
    std::vector<Extent> extents;
    std::uint64_t streamSize = 0;
    bool foundData = false;
    for (const Row& row : attrs) {
        if (row.key.size() < 10 || u32(row.key.data() + 8) != 0x80) continue;
        if (!streamExtents(row.value, &extents, &streamSize)) continue;
        foundData = true;
        break;
    }
    if (!foundData || streamSize != entry.size) return ByteStorePtr();
    class ReFsFileStore final : public IByteStore {
    public:
        ReFsFileStore(ByteStorePtr image, std::uint32_t clusterSize, std::uint64_t size,
                      std::vector<Extent> extents, std::map<std::uint64_t, std::uint64_t> containers,
                      std::uint32_t cpc, std::uint64_t volumeClusters)
            : image_(std::move(image)), clusterSize_(clusterSize), size_(size),
              extents_(std::move(extents)), containers_(std::move(containers)), cpc_(cpc),
              volumeClusters_(volumeClusters) {}
        std::int64_t capacity() const override { return static_cast<std::int64_t>(size_); }
        int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
            if (!image_ || !dst || pos < 0 || count <= 0 || std::uint64_t(pos) >= size_) return 0;
            const std::uint64_t wanted = std::min<std::uint64_t>(std::uint64_t(count), size_ - pos);
            std::fill(dst, dst + wanted, std::uint8_t(0));
            const std::uint32_t shift = containerShift(cpc_);
            if (!shift || (cpc_ & (cpc_ - 1u))) return 0;
            for (const Extent& extent : extents_) {
                const std::uint64_t begin = extent.fileCluster * clusterSize_;
                const std::uint64_t end = begin + std::uint64_t(extent.count) * clusterSize_;
                const std::uint64_t readBegin = std::max<std::uint64_t>(begin, std::uint64_t(pos));
                const std::uint64_t readEnd = std::min<std::uint64_t>(end, std::uint64_t(pos) + wanted);
                if (readBegin >= readEnd || extent.hole) continue;
                std::uint64_t vlcn = extent.volumeCluster + (readBegin - begin) / clusterSize_;
                std::uint64_t physical = 0;
                const std::uint64_t cid = vlcn >> shift;
                const auto found = containers_.find(cid);
                if (found == containers_.end()) return 0;
                physical = found->second + (vlcn & (cpc_ - 1u));
                std::uint64_t remaining = readEnd - readBegin;
                std::uint64_t destination = readBegin - std::uint64_t(pos);
                std::uint64_t sourceOffset = physical * clusterSize_ + (readBegin - begin) % clusterSize_;
                while (remaining) {
                    const int part = int(std::min<std::uint64_t>(remaining, 1u << 20));
                    const int got = image_->read(static_cast<std::int64_t>(sourceOffset), dst + destination, part);
                    if (got != part) return 0;
                    remaining -= std::uint64_t(part);
                    destination += std::uint64_t(part);
                    sourceOffset += std::uint64_t(part);
                }
            }
            return int(wanted);
        }
    private:
        ByteStorePtr image_;
        std::uint32_t clusterSize_;
        std::uint64_t size_;
        std::vector<Extent> extents_;
        std::map<std::uint64_t, std::uint64_t> containers_;
        std::uint32_t cpc_;
        std::uint64_t volumeClusters_;
    };
    return std::make_shared<ReFsFileStore>(image_, clusterSize_, streamSize, extents, containers_,
                                           clustersPerContainer_, volumeClusters_);
}

}  // namespace fs
}  // namespace peare

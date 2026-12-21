#include "HfsReader.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <string>

namespace peare {
namespace fs {
namespace {

std::uint16_t word(const std::uint8_t* p) {
    return (std::uint16_t(p[0]) << 8) | p[1];
}

std::uint32_t longWord(const std::uint8_t* p) {
    return (std::uint32_t(word(p)) << 16) | word(p + 2);
}

std::string macName(const std::uint8_t* p, std::size_t length) {
    static const std::uint16_t high[] = {
        0x00c4,0x00c5,0x00c7,0x00c9,0x00d1,0x00d6,0x00dc,0x00e1,0x00e0,0x00e2,0x00e4,0x00e3,0x00e5,0x00e7,0x00e9,0x00e8,
        0x00ea,0x00eb,0x00ed,0x00ec,0x00ee,0x00ef,0x00f1,0x00f3,0x00f2,0x00f4,0x00f6,0x00f5,0x00fa,0x00f9,0x00fb,0x00fc,
        0x2020,0x00b0,0x00a2,0x00a3,0x00a7,0x2022,0x00b6,0x00df,0x00ae,0x00a9,0x2122,0x00b4,0x00a8,0x2260,0x00c6,0x00d8,
        0x221e,0x00b1,0x2264,0x2265,0x00a5,0x00b5,0x2202,0x2211,0x220f,0x03c0,0x222b,0x00aa,0x00ba,0x03a9,0x00e6,0x00f8,
        0x00bf,0x00a1,0x00ac,0x221a,0x0192,0x2248,0x2206,0x00ab,0x00bb,0x2026,0x00a0,0x00c0,0x00c3,0x00d5,0x0152,0x0153,
        0x2013,0x2014,0x201c,0x201d,0x2018,0x2019,0x00f7,0x25ca,0x00ff,0x0178,0x2044,0x20ac,0x2039,0x203a,0xfb01,0xfb02,
        0x2021,0x00b7,0x201a,0x201e,0x2030,0x00c2,0x00ca,0x00c1,0x00cb,0x00c8,0x00cd,0x00ce,0x00cf,0x00cc,0x00d3,0x00d4,
        0xf8ff,0x00d2,0x00da,0x00db,0x00d9,0x0131,0x02c6,0x02dc,0x00af,0x02d8,0x02d9,0x02da,0x00b8,0x02dd,0x02db,0x02c7
    };
    std::string result;
    for (std::size_t i = 0; i < length; ++i) {
        unsigned c = p[i] < 128 ? p[i] : high[p[i] - 128];
        if (c == 0) return {};
        if (c == '/') c = ':';
        if (c < 128) result.push_back(char(c));
        else if (c < 0x800) {
            result.push_back(char(0xc0 | (c >> 6)));
            result.push_back(char(0x80 | (c & 63)));
        } else {
            result.push_back(char(0xe0 | (c >> 12)));
            result.push_back(char(0x80 | ((c >> 6) & 63)));
            result.push_back(char(0x80 | (c & 63)));
        }
    }
    return result;
}

bool recordRange(const std::vector<std::uint8_t>& node, unsigned index,
                 std::size_t* start, std::size_t* end) {
    const unsigned count = word(node.data() + 10);
    if (count > (node.size() - 16) / 2 || index >= count) return false;
    const std::size_t table = node.size() - 2 * (count + 1);
    *start = word(node.data() + node.size() - 2 * (index + 1));
    *end = word(node.data() + node.size() - 2 * (index + 2));
    return *start >= 14 && *end > *start && *end <= table;
}

std::size_t dataOffset(std::size_t start, unsigned keyLength) {
    return start + ((keyLength + 2u) & ~1u);
}

}  // namespace

bool HfsReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    if (!data || size < 1024 + 162) return false;
    const std::uint8_t* m = data + 1024;
    const std::uint32_t block = longWord(m + 20);
    return word(m) == 0x4244 && word(m + 124) != 0x482b && word(m + 124) != 0x4858 &&
           block >= 512 && block % 512 == 0 && word(m + 18) != 0 &&
           word(m + 28) >= 3 && m[36] > 0 && m[36] <= 27;
}

HfsReader::HfsReader(ByteStorePtr image) : image_(std::move(image)) {
    valid_ = initialize();
    if (!valid_) error_ = "Invalid or unsupported Macintosh HFS volume";
}

HfsReader::Fork HfsReader::readFork(const std::uint8_t* p, std::size_t lengthOffset,
                                    std::size_t extentOffset) const {
    Fork fork;
    fork.length = longWord(p + lengthOffset);
    for (unsigned i = 0; i < 3; ++i) {
        Extent e = {word(p + extentOffset + i * 4), word(p + extentOffset + i * 4 + 2)};
        if (e.count) fork.extents.push_back(e);
    }
    return fork;
}

bool HfsReader::initialize() {
    std::uint8_t header[162 + 1024];
    if (!image_ || !image_->readExactlyChecked(0, header, sizeof(header)) ||
        !hasPrefix(header, sizeof(header))) return false;
    const std::uint8_t* m = header + 1024;
    blockSize_ = longWord(m + 20);
    blockCount_ = word(m + 18);
    firstBlock_ = word(m + 28);
    if (image_->capacity() < 0 ||
        std::uint64_t(firstBlock_) * 512 + std::uint64_t(blockCount_) * blockSize_ >
            std::uint64_t(image_->capacity())) return false;
    const Fork ext = readFork(m, 130, 134);
    const Fork catalog = readFork(m, 146, 150);
    overflow_ = forkStore(ext, 3, false);
    if (!overflow_) return false;
    catalog_ = forkStore(catalog, 4, false);
    std::uint32_t first = 0;
    if (!catalog_ || !firstNode(catalog_, 1, false, 0, true, &first)) return false;
    std::vector<Entry> root;
    return readChildren(1, &root) && root.size() == 1 && root[0].directory && root[0].id == 2;
}

bool HfsReader::readNode(const ByteStorePtr& tree, std::uint32_t number,
                         std::vector<std::uint8_t>* data) const {
    const std::uint64_t offset = std::uint64_t(number) * 512;
    if (!tree || tree->capacity() < 512 || offset > std::uint64_t(tree->capacity() - 512))
        return false;
    data->resize(512);
    return tree->readExactlyChecked(std::int64_t(offset), data->data(), 512);
}

bool HfsReader::firstNode(const ByteStorePtr& tree, std::uint32_t id, bool resource,
                          std::uint16_t block, bool catalog, std::uint32_t* node) const {
    std::vector<std::uint8_t> data;
    if (!readNode(tree, 0, &data) || data[8] != 1 || word(data.data() + 32) != 512)
        return false;
    std::uint32_t current = longWord(data.data() + 16);
    std::set<std::uint32_t> seen;
    while (current) {
        if (!seen.insert(current).second || !readNode(tree, current, &data)) return false;
        if (data[8] == 0xff) {
            *node = current;
            return true;
        }
        if (data[8] != 0 || seen.size() > 64) return false;
        const unsigned count = word(data.data() + 10);
        std::uint32_t next = 0;
        for (unsigned i = 0; i < count; ++i) {
            std::size_t start, end;
            if (!recordRange(data, i, &start, &end)) return false;
            const unsigned length = data[start];
            const std::size_t value = dataOffset(start, length);
            if (length < (catalog ? 6u : 7u) || value + 4 > end) return false;
            const std::uint32_t keyId = longWord(data.data() + start + 2);
            bool before = keyId < id;
            if (catalog && keyId == id) {
                if (start + 7 > value) return false;
                before = data[start + 6] == 0;
            } else if (!catalog && keyId == id) {
                const bool keyResource = data[start + 1] != 0;
                before = keyResource < resource ||
                         (keyResource == resource && word(data.data() + start + 6) < block);
            }
            if (!before && next) break;
            next = longWord(data.data() + value);
            if (!before) break;
        }
        if (!next) return false;
        current = next;
    }
    return false;
}

bool HfsReader::overflow(std::uint32_t id, bool resource, std::uint16_t block,
                         std::vector<Extent>* extents) const {
    std::uint32_t node = 0;
    if (!firstNode(overflow_, id, resource, block, false, &node)) return false;
    std::set<std::uint32_t> seen;
    while (node && seen.insert(node).second) {
        std::vector<std::uint8_t> data;
        if (!readNode(overflow_, node, &data) || data[8] != 0xff) return false;
        const unsigned count = word(data.data() + 10);
        for (unsigned i = 0; i < count; ++i) {
            std::size_t start, end;
            if (!recordRange(data, i, &start, &end) || data[start] != 7 || start + 20 > end)
                return false;
            const std::uint32_t keyId = longWord(data.data() + start + 2);
            const bool keyResource = data[start + 1] != 0;
            const std::uint16_t keyBlock = word(data.data() + start + 6);
            if (keyId == id && keyResource == resource && keyBlock == block) {
                const std::size_t oldSize = extents->size();
                for (unsigned j = 0; j < 3; ++j) {
                    Extent e = {word(data.data() + start + 8 + j * 4),
                                word(data.data() + start + 10 + j * 4)};
                    if (e.count) extents->push_back(e);
                }
                return extents->size() != oldSize;
            }
            if (keyId > id) return false;
        }
        node = longWord(data.data());
    }
    return false;
}

ByteStorePtr HfsReader::forkStore(const Fork& fork, std::uint32_t id, bool resource) const {
    if (!image_) return {};
    if (!fork.length) return std::make_shared<MemoryStore>(std::vector<std::uint8_t>());
    std::vector<Extent> extents = fork.extents;
    std::vector<ByteStorePtr> parts;
    std::uint32_t blocks = 0;
    const std::uint32_t needed = (fork.length - 1) / blockSize_ + 1;
    if (needed > blockCount_) return {};
    std::map<std::uint16_t, std::uint16_t> used;
    std::size_t at = 0;
    while (blocks < needed) {
        if (at == extents.size() && !overflow(id, resource, std::uint16_t(blocks), &extents))
            return {};
        const Extent e = extents[at++];
        if (!e.count || e.start >= blockCount_ || e.count > blockCount_ - e.start ||
            e.count > blockCount_ - blocks) return {};
        const auto next = used.lower_bound(e.start);
        if ((next != used.end() && unsigned(e.start) + e.count > next->first) ||
            (next != used.begin() && unsigned(std::prev(next)->first) +
             std::prev(next)->second > e.start)) return {};
        used.emplace(e.start, e.count);
        const std::uint64_t offset = std::uint64_t(firstBlock_) * 512 +
                                     std::uint64_t(e.start) * blockSize_;
        const std::uint64_t bytes = std::uint64_t(e.count) * blockSize_;
        parts.push_back(std::make_shared<SubStore>(image_, std::int64_t(offset), std::int64_t(bytes)));
        blocks += e.count;
    }
    ByteStorePtr joined = std::make_shared<ConcatStore>(std::move(parts));
    return std::make_shared<SubStore>(joined, 0, fork.length);
}

bool HfsReader::loadChildren(std::uint32_t parent) const {
    std::lock_guard<std::mutex> lock(cacheMutex_);
    if (directoryCache_.count(parent)) return true;
    std::vector<Entry> entries;
    if (!readChildren(parent, &entries)) return false;
    auto& cache = directoryCache_[parent];
    for (const Entry& entry : entries)
        if (!cache.emplace(entry.name, entry).second) {
            directoryCache_.erase(parent);
            return false;
        }
    return true;
}

bool HfsReader::child(std::uint32_t parent, const std::string& name, Entry* result) const {
    if (!loadChildren(parent)) return false;
    std::lock_guard<std::mutex> lock(cacheMutex_);
    const auto& entries = directoryCache_.at(parent);
    const auto found = entries.find(name);
    if (found == entries.end()) return false;
    *result = found->second;
    return true;
}

bool HfsReader::readChildren(std::uint32_t parent, std::vector<Entry>* result) const {
    std::uint32_t node = 0;
    if (!firstNode(catalog_, parent, false, 0, true, &node)) return false;
    std::set<std::uint32_t> seen;
    while (node && seen.insert(node).second) {
        std::vector<std::uint8_t> data;
        if (!readNode(catalog_, node, &data) || data[8] != 0xff) return false;
        const unsigned count = word(data.data() + 10);
        for (unsigned i = 0; i < count; ++i) {
            std::size_t start, end;
            if (!recordRange(data, i, &start, &end)) return false;
            const unsigned length = data[start];
            if (length < 6 || start + 7 > end) return false;
            const unsigned nameLength = data[start + 6];
            const std::size_t value = dataOffset(start, length);
            if (nameLength > 31 || length < 6 + nameLength || value + 2 > end) return false;
            const std::uint32_t keyParent = longWord(data.data() + start + 2);
            if (keyParent > parent) return true;
            if (keyParent != parent) continue;
            const unsigned type = word(data.data() + value);
            if (type == 0x0300 || type == 0x0400) continue;
            if ((type != 0x0100 && type != 0x0200) || !nameLength) return false;
            if (value + (type == 0x0100 ? 70 : 102) > end) return false;
            Entry e = {};
            e.name = macName(data.data() + start + 7, nameLength);
            if (e.name.empty()) return false;
            e.directory = type == 0x0100;
            e.id = longWord(data.data() + value + (e.directory ? 6 : 20));
            if (!e.id) return false;
            if (!e.directory) {
                e.data = readFork(data.data() + value, 26, 74);
                e.resource = readFork(data.data() + value, 36, 86);
            }
            result->push_back(e);
        }
        node = longWord(data.data());
    }
    return node == 0;
}

bool HfsReader::resolve(const std::string& path, Entry* result, int* fork) const {
    Entry current = {};
    current.id = 2;
    current.directory = true;
    *fork = -1;
    std::size_t pos = path.empty() || path[0] != '/' ? 0 : 1;
    while (pos < path.size()) {
        const std::size_t end = path.find('/', pos);
        const std::string part = path.substr(pos, end == std::string::npos ? end : end - pos);
        if (current.directory) {
            Entry next = {};
            if (!child(current.id, part, &next)) return false;
            current = next;
        } else {
            if (!current.resource.length || *fork != -1) return false;
            if (part == "Data Fork") *fork = 0;
            else if (part == "Resource Fork") *fork = 1;
            else return false;
        }
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    *result = current;
    return true;
}

std::vector<DiscEntry> HfsReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    Entry current = {};
    int fork = -1;
    if (!valid_ || !resolve(path, &current, &fork) || fork != -1) return result;
    if (!current.directory) {
        if (current.resource.length) {
            result.push_back(DiscEntry("Data Fork", false, current.data.length));
            result.push_back(DiscEntry("Resource Fork", false, current.resource.length));
        }
        return result;
    }
    if (!loadChildren(current.id)) return result;
    std::lock_guard<std::mutex> lock(cacheMutex_);
    for (const auto& pair : directoryCache_.at(current.id)) {
        const Entry& e = pair.second;
        const bool dir = e.directory || e.resource.length != 0;
        result.push_back(DiscEntry(e.name, dir, dir ? 0 : e.data.length));
    }
    return result;
}

ByteStorePtr HfsReader::openFile(const std::string& path) const {
    Entry entry = {};
    int fork = -1;
    if (!valid_ || !resolve(path, &entry, &fork) || entry.directory) return {};
    if (fork == 1) return forkStore(entry.resource, entry.id, true);
    if (fork == 0 || !entry.resource.length) return forkStore(entry.data, entry.id, false);
    return {};
}

}  // namespace fs
}  // namespace peare

#include "LittleFsReader.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <set>

namespace peare {
namespace fs {
namespace {

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
        (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint32_t be32(const std::uint8_t* p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
        (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
}

std::uint32_t crc32(std::uint32_t crc, const std::uint8_t* data, std::size_t size) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t = {};
        for (unsigned i = 0; i < t.size(); ++i) {
            std::uint32_t v = i;
            for (unsigned b = 0; b < 8; ++b) v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0u);
            t[i] = v;
        }
        return t;
    }();
    while (size--) crc = (crc >> 8) ^ table[(crc ^ *data++) & 255];
    return crc;
}

unsigned popcount(std::uint32_t value) {
    unsigned n = 0;
    while (value) { value &= value - 1; ++n; }
    return n;
}

std::uint32_t ctzIndex(std::uint32_t position, std::uint32_t blockSize,
                       std::uint32_t* offset) {
    const std::uint32_t stride = blockSize - 8;
    std::uint32_t index = position / stride;
    if (index) {
        index = (position - 4 * (popcount(index - 1) + 2)) / stride;
        *offset = position - stride * index - 4 * popcount(index);
    } else {
        *offset = position;
    }
    return index;
}

class CtzStore final : public IByteStore {
public:
    CtzStore(ByteStorePtr disc, std::uint32_t blockSize, std::uint32_t blockCount,
             std::uint32_t head, std::uint32_t size)
        : disc_(std::move(disc)), blockSize_(blockSize), blockCount_(blockCount), head_(head), size_(size) {
        if (!size) { valid_ = true; return; }
        std::uint32_t offset = 0;
        last_ = ctzIndex(size - 1, blockSize, &offset);
        valid_ = last_ < blockCount && head < blockCount;
    }

    std::int64_t capacity() const override { return size_; }
    bool validate() const override { return valid_; }
    bool cheapRandomAccess() const override { return disc_ && disc_->cheapRandomAccess(); }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!valid_ || !dst || pos < 0 || pos >= size_ || count <= 0) return 0;
        int done = 0;
        const int wanted = static_cast<int>(std::min<std::int64_t>(count, size_ - pos));
        while (done < wanted) {
            std::uint32_t offset = 0;
            const std::uint32_t index = ctzIndex(static_cast<std::uint32_t>(pos + done), blockSize_, &offset);
            if (index > last_ || offset >= blockSize_) break;
            std::uint32_t block = head_, current = last_;
            while (current > index) {
                std::uint32_t distance = current - index;
                unsigned skip = 0;
                while ((distance >>= 1) != 0 && (current & ((1u << (skip + 1)) - 1)) == 0) ++skip;
                std::uint8_t pointer[4];
                if (!disc_->readExactlyChecked(std::int64_t(block) * blockSize_ + 4 * skip, pointer, 4)) return done;
                block = le32(pointer);
                if (block >= blockCount_) return done;
                current -= 1u << skip;
            }
            const int n = static_cast<int>(std::min<std::uint32_t>(blockSize_ - offset, wanted - done));
            if (!disc_->readExactlyChecked(std::int64_t(block) * blockSize_ + offset, dst + done, n)) break;
            done += n;
        }
        return done;
    }

private:
    ByteStorePtr disc_;
    std::uint32_t blockSize_;
    std::uint32_t blockCount_;
    std::uint32_t head_;
    std::uint32_t size_;
    std::uint32_t last_ = 0;
    bool valid_ = false;
};

}  // namespace

const std::size_t LittleFsReader::MaxBlockSize;

bool LittleFsReader::findSuperblock(const std::uint8_t* data, std::size_t size,
                                    std::uint32_t* blockSize, std::uint32_t* blockCount) {
    if (!data || size < 44 || !blockSize || !blockCount) return false;
    if (be32(data + 4) != 0xf00ffff7u || std::memcmp(data + 8, "littlefs", 8) != 0 ||
        be32(data + 16) != 0x2fe00010u) return false;
    const std::uint32_t version = le32(data + 20), block = le32(data + 24), count = le32(data + 28);
    if ((version >> 16) != 2 || (version & 0xffff) > 1 || block < 128 ||
        block > MaxBlockSize || count < 2) return false;
    *blockSize = block;
    *blockCount = count;
    return true;
}

bool LittleFsReader::findLegacySuperblock(const std::uint8_t* data, std::size_t size,
                                          std::uint32_t* blockSize, std::uint32_t* blockCount) {
    if (!data || size < 52 || !blockSize || !blockCount || (data[16] != 0x2e && data[16] != 0xe2) ||
        data[17] != 20 || data[19] != 8) return false;
    const std::size_t magic = 40 + data[18];
    if (magic + 12 > size || std::memcmp(data + magic, "littlefs", 8) != 0) return false;
    const std::uint32_t block = le32(data + 28), count = le32(data + 32), version = le32(data + 36);
    if ((version >> 16) != 1 || (version & 0xffff) > 1 || block < 128 ||
        block > MaxBlockSize || count < 2) return false;
    *blockSize = block;
    *blockCount = count;
    return true;
}

bool LittleFsReader::findAlternateSuperblock(const ByteStorePtr& disc, std::uint32_t* blockSize,
                                             std::uint32_t* blockCount) {
    std::uint8_t prefix[16];
    if (!disc || !blockSize || !blockCount || disc->capacity() < 172 ||
        !disc->readExactlyChecked(0, prefix, sizeof(prefix))) return false;
    bool erased = true;
    for (auto byte : prefix) if (byte != 0xff) erased = false;
    std::uint8_t legacyTag[4] = {};
    if (!erased && be32(prefix + 4) != 0xf00ffff7u &&
        (!disc->readExactlyChecked(16, legacyTag, 4) || (legacyTag[0] != 0x2e && legacyTag[0] != 0xe2) ||
         legacyTag[1] != 20 || legacyTag[3] != 8)) return false;
    std::vector<std::uint8_t> data(65536 + 306);
    const std::int64_t limit = std::min<std::int64_t>(disc->capacity() / 2, MaxBlockSize);
    for (std::int64_t start = 128; start <= limit; start += 65536) {
        const int candidates = static_cast<int>(std::min<std::int64_t>(65536, limit - start + 1));
        const int available = static_cast<int>(std::min<std::int64_t>(candidates + 306, disc->capacity() - start));
        if (!disc->readExactlyChecked(start, data.data(), available)) return false;
        for (int i = 0; i < candidates; ++i) {
            if (data[i + 4] != 0xf0 && data[i + 16] != 0x2e && data[i + 16] != 0xe2) continue;
            std::uint32_t block = 0, count = 0;
            if ((findSuperblock(data.data() + i, std::size_t(available - i), &block, &count) ||
                 findLegacySuperblock(data.data() + i, std::size_t(available - i), &block, &count)) && block == start + i &&
                std::uint64_t(block) * count <= std::uint64_t(disc->capacity())) {
                *blockSize = block;
                *blockCount = count;
                return true;
            }
        }
    }
    return false;
}

LittleFsReader::LittleFsReader(ByteStorePtr disc) : disc_(std::move(disc)) {
    error_ = "Invalid LittleFS superblock";
    std::vector<std::uint8_t> header(307);
    if (!disc_ || disc_->capacity() < 52) return;
    header.resize(static_cast<std::size_t>(std::min<std::int64_t>(307, disc_->capacity())));
    if (!disc_->readExactlyChecked(0, header.data(), static_cast<int>(header.size()))) return;
    legacy_ = findLegacySuperblock(header.data(), header.size(), &blockSize_, &blockCount_);
    if (!legacy_ && !findSuperblock(header.data(), header.size(), &blockSize_, &blockCount_)) {
        if (!findAlternateSuperblock(disc_, &blockSize_, &blockCount_)) return;
        const int n = static_cast<int>(std::min<std::uint32_t>(blockSize_, 307));
        if (!disc_->readExactlyChecked(blockSize_, header.data(), n)) return;
        legacy_ = findLegacySuperblock(header.data(), n, &blockSize_, &blockCount_);
    }
    if (disc_->capacity() < 0 || blockSize_ < 128 || blockCount_ < 2 ||
        std::uint64_t(blockSize_) * blockCount_ > std::uint64_t(disc_->capacity())) return;
    if (legacy_) {
        std::vector<std::uint8_t> super;
        const std::uint32_t geometry = blockSize_;
        if (!readLegacyPair(Pair(0, 1), &super) || super.size() < 52 ||
            !findLegacySuperblock(super.data(), super.size(), &blockSize_, &blockCount_) ||
            blockSize_ != geometry || std::uint64_t(blockSize_) * blockCount_ > std::uint64_t(disc_->capacity())) return;
        root_ = Pair(le32(super.data() + 20), le32(super.data() + 24));
        std::vector<std::uint8_t> root;
        if (!readLegacyPair(root_, &root)) return;
        valid_ = true;
        error_.clear();
        return;
    }
    // The other superblock may contain a newer block count after a grow.
    blockCount_ = static_cast<std::uint32_t>(std::min<std::uint64_t>(
        std::uint64_t(disc_->capacity()) / blockSize_, UINT32_MAX));
    std::uint32_t diskBlockCount = 0;
    Pair current(0, 1);
    std::set<std::pair<std::uint32_t, std::uint32_t>> visited;
    std::uint32_t global[3] = {0, 0, 0};
    bool found = false;
    while (current.first != UINT32_MAX && current.second != UINT32_MAX) {
        const auto key = std::minmax(current.first, current.second);
        if (!visited.insert(key).second || visited.size() > blockCount_) return;
        Directory dir;
        // The global move state lives on the threaded metadata list. Do not
        // materialize directory entries while locating it and the root.
        if (!fetch(current, &dir, false)) return;
        const auto super = dir.entries.find(0);
        if (super != dir.entries.end() && super->second.kind == 0xff && super->second.name == "littlefs") {
            std::uint8_t data[24];
            if (super->second.structure != 0x201 || super->second.size != sizeof(data) ||
                !disc_->readExactlyChecked(static_cast<std::int64_t>(super->second.inlineOffset), data, sizeof(data)) ||
                (le32(data) >> 16) != 2 || (le32(data) & 0xffff) > 1 ||
                le32(data + 4) != blockSize_ || le32(data + 8) < 2 || le32(data + 8) > blockCount_) return;
            diskBlockCount = le32(data + 8);
            root_ = current;
            found = true;
        }
        for (unsigned i = 0; i < 3; ++i) global[i] ^= dir.global[i];
        current = dir.tail;
    }
    if (!found || current.first != current.second) return;
    blockCount_ = diskBlockCount;
    moveTag_ = global[0] + ((global[0] >> 31) & 1u);
    movePair_ = Pair(global[1], global[2]);
    valid_ = true;
    error_.clear();
}

bool LittleFsReader::fetch(Pair pair, Directory* dir, bool allEntries) const {
    if (pair.first >= blockCount_ || pair.second >= blockCount_ || pair.first == pair.second) return false;
    std::uint8_t a[4], b[4];
    if (!disc_->readExactlyChecked(std::int64_t(pair.first) * blockSize_, a, 4) ||
        !disc_->readExactlyChecked(std::int64_t(pair.second) * blockSize_, b, 4)) return false;
    const std::uint32_t difference = le32(b) - le32(a);
    if (difference && difference < 0x80000000u) std::swap(pair.first, pair.second);
    Directory result;
    if (fetchBlock(pair.first, &result, allEntries)) { *dir = std::move(result); return true; }
    result = Directory();
    if (!fetchBlock(pair.second, &result, allEntries)) return false;
    *dir = std::move(result);
    return true;
}

bool LittleFsReader::readLegacyPair(Pair pair, std::vector<std::uint8_t>* data) const {
    if (!data || pair.first >= blockCount_ || pair.second >= blockCount_ || pair.first == pair.second)
        return false;
    data->clear();
    for (const std::uint32_t block : {pair.first, pair.second}) {
        std::uint8_t header[16];
        const std::int64_t start = std::int64_t(block) * blockSize_;
        if (!disc_->readExactlyChecked(start, header, sizeof(header))) continue;
        const std::uint32_t size = le32(header + 4) & 0x7fffffffu;
        if (size < 20 || size > blockSize_) continue;
        if (!data->empty() && std::uint32_t(le32(header) - le32(data->data())) >= 0x80000000u) continue;
        std::vector<std::uint8_t> candidate(size);
        if (!disc_->readExactlyChecked(start, candidate.data(), static_cast<int>(size)) ||
            crc32(0xffffffffu, candidate.data(), candidate.size()) != 0) continue;
        data->swap(candidate);
    }
    return !data->empty();
}

bool LittleFsReader::legacyMoved(const Entry& entry, bool* moved) const {
    *moved = false;
    std::vector<std::uint8_t> data;
    if (!readLegacyPair(Pair(0, 1), &data)) return false;
    Pair current(le32(data.data() + 8), le32(data.data() + 12));
    std::set<std::pair<std::uint32_t, std::uint32_t>> visited;
    while (current.first != UINT32_MAX && current.second != UINT32_MAX) {
        if (!visited.insert(std::minmax(current.first, current.second)).second) return false;
        if (!readLegacyPair(current, &data)) return false;
        for (std::size_t pos = 16; pos + 4 <= data.size() - 4;) {
            const std::size_t length = 4u + data[pos + 1] + data[pos + 2] + data[pos + 3];
            if (length > data.size() - 4 - pos) return false;
            if (!(data[pos] & 0x80) && data[pos + 1] >= 8 &&
                le32(data.data() + pos + 4) == entry.pair.first &&
                le32(data.data() + pos + 8) == entry.pair.second) {
                *moved = true;
                return true;
            }
            pos += length;
        }
        current = Pair(le32(data.data() + 8), le32(data.data() + 12));
    }
    return true;
}

bool LittleFsReader::legacyDirectory(Pair pair, std::vector<Entry>* entries) const {
    std::set<std::pair<std::uint32_t, std::uint32_t>> visited;
    entries->clear();
    while (true) {
        if (!visited.insert(std::minmax(pair.first, pair.second)).second) return false;
        std::vector<std::uint8_t> data;
        if (!readLegacyPair(pair, &data)) return false;
        const std::uint32_t size = le32(data.data() + 4);
        for (std::size_t pos = 16; pos < data.size() - 4;) {
            if (pos + 4 > data.size() - 4) return false;
            const unsigned type = data[pos] & 0x7f, extra = data[pos + 1], attrs = data[pos + 2];
            const unsigned name = data[pos + 3];
            const std::size_t length = 4u + extra + attrs + name;
            if (length > data.size() - 4 - pos) return false;
            if (type == 0x11 || type == 0x22) {
                if (extra < 8 || !name) return false;
                Entry entry;
                entry.kind = type == 0x11 ? 1 : 2;
                entry.structure = type == 0x11 ? 0x202 : 0x200;
                entry.pair = Pair(le32(data.data() + pos + 4), le32(data.data() + pos + 8));
                entry.size = type == 0x11 ? entry.pair.second : 0;
                entry.name.assign(reinterpret_cast<const char*>(data.data() + pos + 4 + extra + attrs), name);
                bool moved = false;
                if ((data[pos] & 0x80) && (!legacyMoved(entry, &moved) || moved)) {
                    if (!moved) return false;
                } else {
                    if (entry.name == "." || entry.name == ".." || entry.name.find('/') != std::string::npos ||
                        entry.name.find('\0') != std::string::npos ||
                        (entry.kind == 2 && (entry.pair.first >= blockCount_ || entry.pair.second >= blockCount_)))
                        return false;
                    entries->push_back(std::move(entry));
                }
            }
            pos += length;
        }
        if (!(size & 0x80000000u)) return true;
        pair = Pair(le32(data.data() + 8), le32(data.data() + 12));
    }
}

bool LittleFsReader::fetchBlock(std::uint32_t block, Directory* dir, bool allEntries) const {
    std::vector<std::uint8_t> bytes(blockSize_);
    if (!disc_->readExactlyChecked(std::int64_t(block) * blockSize_, bytes.data(), static_cast<int>(blockSize_))) return false;
    std::uint32_t crc = crc32(0xffffffffu, bytes.data(), 4), previous = 0xffffffffu;
    std::size_t pos = 4;
    Directory pending, committed;
    bool found = false;
    while (pos + 4 <= bytes.size()) {
        const std::uint32_t tag = be32(bytes.data() + pos) ^ previous;
        if ((tag & 0x80000000u) || tag == 0) break;
        const unsigned type = (tag >> 20) & 0x7ff, id = (tag >> 10) & 0x3ff;
        const unsigned size = tag & 0x3ff;
        const std::size_t length = size == 0x3ff ? 0 : size;
        if (length > bytes.size() - pos - 4) break;
        crc = crc32(crc, bytes.data() + pos, 4);
        pos += 4;
        previous = tag;
        if ((type & 0x780) == 0x500) {
            if (length < 4 || le32(bytes.data() + pos) != crc) break;
            committed = pending;
            found = true;
            previous ^= (type & 1u) << 31;
            crc = 0xffffffffu;
            pos += length;
            continue;
        }
        crc = crc32(crc, bytes.data() + pos, length);
        const std::uint8_t* data = bytes.data() + pos;
        if ((type & 0x700) == 0x400) {
            const int shift = static_cast<std::int8_t>(type & 0xff);
            std::map<unsigned, Entry> shifted;
            for (const auto& item : pending.entries) {
                if (shift < 0 && item.first >= id && item.first < id + unsigned(-shift)) continue;
                const int next = int(item.first) + (item.first >= id ? shift : 0);
                if (next >= 0 && next < 0x3ff && (allEntries || next == 0))
                    shifted[unsigned(next)] = item.second;
            }
            pending.entries.swap(shifted);
        } else if ((type & 0x700) == 0 && id < 0x3ff && (allEntries || id == 0)) {
            Entry& entry = pending.entries[id];
            if (size == 0x3ff) { entry.kind = 0; entry.name.clear(); }
            else { entry.kind = type; entry.name.assign(reinterpret_cast<const char*>(data), length); }
        } else if ((type & 0x700) == 0x200 && id < 0x3ff && (allEntries || id == 0)) {
            Entry& entry = pending.entries[id];
            entry.structure = size == 0x3ff ? 0 : type;
            if (type == 0x200 && length == 8) entry.pair = Pair(le32(data), le32(data + 4));
            else if (type == 0x202 && length == 8) {
                entry.pair.first = le32(data);
                entry.size = le32(data + 4);
            } else if (type == 0x201) {
                entry.size = static_cast<std::uint32_t>(length);
                entry.inlineOffset = std::uint64_t(block) * blockSize_ + pos;
            }
        } else if ((type & 0x700) == 0x600 && length == 8) {
            pending.tail = Pair(le32(data), le32(data + 4));
            pending.split = (type & 1) != 0;
        } else if (type == 0x7ff) {
            if (size == 0x3ff) {
                for (auto& value : pending.global) value = 0;
            } else if (length == 12) {
                for (unsigned i = 0; i < 3; ++i) pending.global[i] = le32(data + 4 * i);
            }
        }
        pos += length;
    }
    if (found) *dir = std::move(committed);
    return found;
}

bool LittleFsReader::directory(Pair pair, std::vector<Entry>* entries) const {
    if (legacy_) return legacyDirectory(pair, entries);
    std::set<std::pair<std::uint32_t, std::uint32_t>> visited;
    entries->clear();
    while (true) {
        const auto key = std::minmax(pair.first, pair.second);
        if (!visited.insert(key).second || visited.size() > blockCount_) return false;
        Directory dir;
        if (!fetch(pair, &dir)) return false;
        const bool moved = ((moveTag_ >> 20) & 0x700) != 0 &&
            (pair.first == movePair_.first || pair.first == movePair_.second ||
             pair.second == movePair_.first || pair.second == movePair_.second);
        const unsigned movedId = (moveTag_ >> 10) & 0x3ff;
        for (const auto& item : dir.entries) {
            if (moved && item.first == movedId) continue;
            const Entry& entry = item.second;
            if (entry.kind != 1 && entry.kind != 2) continue;
            if (entry.name.empty() || entry.name == "." || entry.name == ".." ||
                entry.name.find('/') != std::string::npos || entry.name.find('\0') != std::string::npos)
                return false;
            if ((entry.kind == 2 && (entry.structure != 0x200 || entry.pair.first >= blockCount_ ||
                                     entry.pair.second >= blockCount_)) ||
                (entry.kind == 1 && entry.structure != 0x201 && entry.structure != 0x202)) return false;
            entries->push_back(entry);
        }
        if (!dir.split) return true;
        pair = dir.tail;
    }
}

bool LittleFsReader::find(const std::string& path, Entry* entry) const {
    Pair pair = root_;
    std::size_t start = 0;
    while (start < path.size() && path[start] == '/') ++start;
    if (start == path.size()) return false;
    while (start < path.size()) {
        const std::size_t end = path.find('/', start);
        const std::string name = path.substr(start, end == std::string::npos ? end : end - start);
        if (name.empty() || name == "." || name == "..") return false;
        std::vector<Entry> entries;
        if (!directory(pair, &entries)) return false;
        const auto found = std::find_if(entries.begin(), entries.end(),
            [&name](const Entry& item) { return item.name == name; });
        if (found == entries.end()) return false;
        *entry = *found;
        if (end == std::string::npos) return true;
        if (entry->kind != 2) return false;
        pair = entry->pair;
        start = end + 1;
    }
    return false;
}

std::vector<DiscEntry> LittleFsReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    std::vector<ByteStorePtr> contents;
    if (!listWithContent(path, &result, &contents)) result.clear();
    return result;
}

bool LittleFsReader::listWithContent(const std::string& path, std::vector<DiscEntry>* entries,
                                    std::vector<ByteStorePtr>* contents) const {
    if (!valid_ || !entries || !contents) return false;
    entries->clear();
    contents->clear();
    Pair pair = root_;
    if (!path.empty() && path != "/") {
        Entry entry;
        if (!find(path, &entry) || entry.kind != 2) return false;
        pair = entry.pair;
    }
    std::vector<Entry> children;
    if (!directory(pair, &children)) return false;
    for (const Entry& entry : children) {
        ByteStorePtr content = entry.kind == 2 ? ByteStorePtr() : fileContent(entry);
        if (entry.kind != 2 && !content) return false;
        entries->emplace_back(entry.name, entry.kind == 2, entry.kind == 2 ? 0 : entry.size);
        contents->push_back(content);
    }
    return true;
}

ByteStorePtr LittleFsReader::fileContent(const Entry& entry) const {
    if (entry.kind != 1) return {};
    if (entry.structure == 0x201)
        return std::make_shared<SubStore>(disc_, static_cast<std::int64_t>(entry.inlineOffset), entry.size);
    if (entry.structure != 0x202) return {};
    auto content = std::make_shared<CtzStore>(disc_, blockSize_, blockCount_, entry.pair.first, entry.size);
    return content->validate() ? content : ByteStorePtr();
}

ByteStorePtr LittleFsReader::openFile(const std::string& path) const {
    Entry entry;
    return valid_ && find(path, &entry) ? fileContent(entry) : ByteStorePtr();
}

}  // namespace fs
}  // namespace peare

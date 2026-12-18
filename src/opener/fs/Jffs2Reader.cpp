#include "Jffs2Reader.h"

#include "../compression/Crc32.h"
#include "../compression/Lzo1x.h"
#include "../modules/DeflateDecoder.h"

#include <algorithm>
#include <limits>
#include <mutex>
#include <utility>

namespace peare {
namespace fs {
namespace {

std::uint16_t word(const std::uint8_t* p, bool big) {
    return big ? (std::uint16_t(p[0]) << 8) | p[1] : p[0] | (std::uint16_t(p[1]) << 8);
}

std::uint32_t dword(const std::uint8_t* p, bool big) {
    return big ? (std::uint32_t(word(p, true)) << 16) | word(p + 2, true)
               : word(p, false) | (std::uint32_t(word(p + 2, false)) << 16);
}

std::uint32_t flashCrc(const std::uint8_t* p, std::size_t n) {
    const auto& table = compression::crc32Table()[0];
    std::uint32_t crc = 0;
    while (n--) crc = (crc >> 8) ^ table[(crc ^ *p++) & 255];
    return crc;
}

bool header(const std::uint8_t* p, bool big, std::uint32_t* length, std::uint16_t* type) {
    if (word(p, big) != 0x1985) return false;
    std::uint8_t normalized[8];
    std::copy_n(p, 8, normalized);
    const std::uint16_t raw = word(p + 2, big);
    if (big) normalized[2] |= 0x20;
    else normalized[3] |= 0x20;
    if (flashCrc(normalized, 8) != dword(p + 8, big)) return false;
    *length = dword(p + 4, big);
    *type = raw;
    return *length >= 12;
}

bool inflateRtime(const std::vector<std::uint8_t>& input, std::size_t size,
                  std::vector<std::uint8_t>* output) {
    std::size_t positions[256] = {};
    output->clear();
    for (std::size_t i = 0; output->size() < size;) {
        if (input.size() - i < 2) return false;
        const std::uint8_t value = input[i++], repeat = input[i++];
        output->push_back(value);
        std::size_t back = positions[value];
        positions[value] = output->size();
        if (repeat > size - output->size()) return false;
        for (unsigned j = 0; j < repeat; ++j) {
            if (back >= output->size()) return false;
            const std::uint8_t byte = (*output)[back++];
            output->push_back(byte);
        }
    }
    return true;
}

// Rubin uses a 16-bit arithmetic interval, with least significant symbol bits first.
bool inflateRubin(const std::vector<std::uint8_t>& input, bool dynamic, std::size_t size,
                  std::vector<std::uint8_t>* output) {
    const unsigned fixed[] = {277, 249, 290, 267, 229, 341, 212, 241};
    unsigned probabilities[8];
    const unsigned divisor = dynamic ? 256 : 1043;
    std::size_t bit = dynamic ? 64 : 0;
    if (input.size() < (dynamic ? 10u : 2u)) return false;
    for (unsigned i = 0; i < 8; ++i) {
        probabilities[i] = dynamic ? input[i] : fixed[i];
        if (!probabilities[i] || probabilities[i] >= divisor) return false;
    }
    const auto pull = [&]() -> int {
        if (bit / 8 >= input.size()) return -1;
        const int value = (input[bit / 8] >> (7 - bit % 8)) & 1;
        ++bit;
        return value;
    };
    std::uint32_t value = 0, range = 65536, low = 0;
    for (unsigned i = 0; i < 16; ++i) value = (value << 1) | pull();
    output->clear();
    output->reserve(size);
    while (output->size() < size) {
        unsigned byte = 0;
        for (unsigned i = 0; i < 8; ++i) {
            while (low >= 32768 || range + low <= 32768) {
                low = (low & 32767) << 1;
                range <<= 1;
                const int next = pull();
                if (next < 0) return false;
                value = ((value & 32767) << 1) | unsigned(next);
            }
            std::uint32_t split = (divisor - probabilities[i]) * range / divisor;
            split = std::max<std::uint32_t>(1, std::min(split, range - 1));
            if (value >= low + split) {
                byte |= 1u << i;
                low += split;
                range -= split;
            } else {
                range = split;
            }
        }
        output->push_back(static_cast<std::uint8_t>(byte));
    }
    return true;
}

bool decode(const ByteStorePtr& image, const Jffs2Reader::Fragment& f,
            std::vector<std::uint8_t>* out) {
    if (f.size > 16 * 1024 * 1024 || f.packedSize > 16 * 1024 * 1024) return false;
    if (f.compression == 1) {
        if (f.packedSize) return false;
        out->assign(f.size, 0);
        return true;
    }
    std::vector<std::uint8_t> packed(f.packedSize);
    if (!image->readExactlyChecked(static_cast<std::int64_t>(f.physical), packed.data(),
                                   static_cast<int>(packed.size())) ||
        flashCrc(packed.data(), packed.size()) != f.crc) return false;
    switch (f.compression) {
    case 0:
    case 4:
        if (packed.size() != f.size) return false;
        out->swap(packed);
        return true;
    case 2: return inflateRtime(packed, f.size, out);
    // The historical on-disk Rubin IDs are reversed relative to their names.
    case 3: return inflateRubin(packed, true, f.size, out);
    case 5: return inflateRubin(packed, false, f.size, out);
    case 6: return compression::inflateZlibExact(packed, f.size, out);
    case 7:
        *out = compression::decompressLzo1xBlock(packed, f.size);
        return out->size() == f.size;
    default: return false;
    }
}

class Jffs2FileStore final : public IByteStore {
public:
    Jffs2FileStore(ByteStorePtr image, std::uint32_t size, std::vector<Jffs2Reader::Extent> extents)
        : image_(std::move(image)), size_(size), extents_(std::move(extents)) {}

    std::int64_t capacity() const override { return size_; }
    bool validate() const override {
        std::vector<std::uint8_t> data;
        for (const auto& extent : extents_)
            if (!decode(image_, extent.fragment, &data)) return false;
        return true;
    }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || pos >= size_) return 0;
        const int wanted = static_cast<int>(std::min<std::int64_t>(count, size_ - pos));
        int done = 0;
        for (const auto& extent : extents_) {
            if (extent.end <= pos) continue;
            const std::int64_t at = pos + done;
            if (at >= extent.end) continue;
            if (at < extent.begin) {
                const int gap = static_cast<int>(std::min<std::int64_t>(extent.begin - at, wanted - done));
                std::fill_n(dst + done, gap, 0);
                done += gap;
                if (done == wanted) return done;
            }
            const std::int64_t start = pos + done;
            if (start >= extent.end) continue;
            const int n = static_cast<int>(std::min<std::int64_t>(extent.end - start, wanted - done));
            std::lock_guard<std::mutex> lock(mutex_);
            if (!cached_ || cachedPhysical_ != extent.fragment.physical) {
                cached_ = false;
                if (!decode(image_, extent.fragment, &cache_)) return done;
                cachedPhysical_ = extent.fragment.physical;
                cached_ = true;
            }
            const std::size_t offset = static_cast<std::size_t>(start - extent.fragment.offset);
            if (offset > cache_.size() || std::size_t(n) > cache_.size() - offset) return done;
            std::copy_n(cache_.data() + offset, n, dst + done);
            done += n;
            if (done == wanted) return done;
        }
        std::fill_n(dst + done, wanted - done, 0);
        return wanted;
    }

private:
    ByteStorePtr image_;
    std::uint32_t size_;
    std::vector<Jffs2Reader::Extent> extents_;
    mutable std::mutex mutex_;
    mutable bool cached_ = false;
    mutable std::uint64_t cachedPhysical_ = 0;
    mutable std::vector<std::uint8_t> cache_;
};

}  // namespace

bool Jffs2Reader::hasHeader(const ByteStorePtr& image) {
    if (!image || image->capacity() < 12) return false;
    std::uint8_t p[12];
    if (!image->readExactlyChecked(0, p, 12)) return false;
    if (hasPrefix(p, 12)) return true;
    // An erased first block is common on flash dumps. Do not scan unrelated files.
    if (p[0] != 0xff || p[1] != 0xff || p[2] != 0xff || p[3] != 0xff) return false;
    const int count = static_cast<int>(std::min<std::int64_t>(image->capacity(), 65536));
    std::vector<std::uint8_t> prefix(count);
    if (!image->readExactlyChecked(0, prefix.data(), count)) return false;
    for (int pos = 4; pos <= count - 12; pos += 4)
        if (hasPrefix(prefix.data() + pos, count - pos)) return true;
    return false;
}

bool Jffs2Reader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    if (!data || size < 12 || !((data[0] == 0x85 && data[1] == 0x19) ||
                              (data[0] == 0x19 && data[1] == 0x85))) return false;
    std::uint32_t len = 0;
    std::uint16_t type = 0;
    return (header(data, false, &len, &type) || header(data, true, &len, &type)) &&
           (type & 0x1fff) >= 1 && (type & 0x1fff) <= 9;
}

Jffs2Reader::Jffs2Reader(ByteStorePtr image) : image_(std::move(image)) {
    valid_ = scan();
    if (!valid_ && error_.empty()) error_ = "Invalid JFFS2 volume";
}

bool Jffs2Reader::scan() {
    if (!hasHeader(image_)) return false;
    std::uint8_t first[12];
    std::int64_t firstPos = 0;
    for (; firstPos <= std::min<std::int64_t>(image_->capacity() - 12, 65524); firstPos += 4) {
        if (!image_->readExactlyChecked(firstPos, first, 12)) return false;
        if (hasPrefix(first, 12)) break;
    }
    if (!hasPrefix(first, 12)) return false;
    const bool big = first[0] == 0x19;
    const std::int64_t length = image_->capacity();
    const std::size_t windowSize = 65536;
    std::vector<std::uint8_t> window(windowSize + 12);
    std::int64_t windowStart = -1;
    int windowLength = 0;
    std::map<std::uint32_t, std::vector<Version>> versions;
    for (std::int64_t pos = firstPos; pos <= length - 12;) {
        if (windowStart < 0 || pos < windowStart || pos + 12 > windowStart + windowLength) {
            windowStart = pos - pos % windowSize;
            windowLength = static_cast<int>(std::min<std::int64_t>(window.size(), length - windowStart));
            if (!image_->readExactlyChecked(windowStart, window.data(), windowLength)) return false;
        }
        const std::uint8_t* p = window.data() + (pos - windowStart);
        std::uint32_t size = 0;
        std::uint16_t type = 0;
        if (!header(p, big, &size, &type) || size > std::uint64_t(length - pos)) {
            if (p[0] == 0xff && p[1] == 0xff && p[2] == 0xff && p[3] == 0xff) {
                const std::uint8_t* end = window.data() + windowLength;
                const std::uint8_t* next = std::find_if(p + 4, end,
                    [](std::uint8_t byte) { return byte != 0xff; });
                const std::int64_t nextPos = windowStart + (next - window.data());
                pos = std::max(pos + 4, nextPos & ~std::int64_t(3));
                continue;
            }
            pos += 4;
            continue;
        }
        if (type & 0x2000) {
            const unsigned kind = type & 0x1fff;
            if (kind == 1 || kind == 2) {
                const unsigned fixed = kind == 1 ? 40 : 68;
                std::uint8_t node[68];
                if (size < fixed || !image_->readExactlyChecked(pos, node, fixed)) return false;
                if (kind == 1) {
                    if (flashCrc(node, 32) != dword(node + 32, big)) return false;
                    const unsigned nameSize = node[28];
                    if (!nameSize || nameSize > 254 || nameSize > size - fixed) return false;
                    std::vector<std::uint8_t> name(nameSize);
                    if (!image_->readExactlyChecked(pos + fixed, name.data(), nameSize) ||
                        flashCrc(name.data(), name.size()) != dword(node + 36, big)) return false;
                    const std::string key(name.begin(), name.end());
                    if (key.find('/') != std::string::npos || key.find('\0') != std::string::npos ||
                        key == "." || key == "..") return false;
                    Dirent& entry = directories_[dword(node + 12, big)][key];
                    const std::uint32_t version = dword(node + 16, big);
                    if (version >= entry.version) {
                        entry.version = version;
                        entry.ino = dword(node + 20, big);
                    }
                } else {
                    if (flashCrc(node, 60) != dword(node + 64, big)) return false;
                    Version v;
                    v.number = dword(node + 16, big);
                    v.mode = dword(node + 20, big);
                    v.size = dword(node + 28, big);
                    v.fragment.offset = dword(node + 44, big);
                    v.fragment.packedSize = dword(node + 48, big);
                    v.fragment.size = dword(node + 52, big);
                    v.fragment.compression = node[56];
                    v.fragment.crc = dword(node + 60, big);
                    v.fragment.physical = static_cast<std::uint64_t>(pos + fixed);
                    if (v.fragment.packedSize != size - fixed) return false;
                    const unsigned kind = v.mode & 0170000;
                    // Device nodes store an encoded device number, not file data.
                    if (kind != 0100000 && kind != 0120000) {
                        v.fragment.size = 0;
                    } else if (v.fragment.offset > v.size || v.fragment.size > v.size - v.fragment.offset) {
                        return false;
                    }
                    versions[dword(node + 12, big)].push_back(v);
                }
            } else if (kind != 3 && kind != 4 && kind != 6 && kind != 8 && kind != 9 &&
                       (type & 0xc000) == 0xc000) {
                error_ = "Unsupported incompatible JFFS2 node";
                return false;
            }
        }
        pos += (std::int64_t(size) + 3) & ~std::int64_t(3);
    }
    for (auto& pair : versions) {
        auto& nodes = pair.second;
        std::stable_sort(nodes.begin(), nodes.end(), [](const Version& a, const Version& b) {
            return a.number < b.number;
        });
        Inode& inode = inodes_[pair.first];
        for (const Version& v : nodes) {
            const std::uint32_t oldSize = inode.size;
            inode.mode = v.mode;
            inode.size = v.size;
            const std::uint32_t begin = v.fragment.offset, end = begin + v.fragment.size;
            if (v.size >= oldSize && (inode.extents.empty() || inode.extents.back().end <= begin)) {
                if (v.fragment.size) {
                    Extent added;
                    added.begin = begin;
                    added.end = end;
                    added.fragment = v.fragment;
                    inode.extents.push_back(added);
                }
                continue;
            }
            std::vector<Extent> updated;
            for (Extent old : inode.extents) {
                old.end = std::min(old.end, v.size);
                if (old.begin >= old.end) continue;
                if (!v.fragment.size || old.end <= begin || old.begin >= end) {
                    updated.push_back(old);
                } else {
                    if (old.begin < begin) {
                        Extent left = old;
                        left.end = begin;
                        updated.push_back(left);
                    }
                    if (old.end > end) {
                        old.begin = end;
                        updated.push_back(old);
                    }
                }
            }
            if (v.fragment.size) {
                Extent added;
                added.begin = begin;
                added.end = end;
                added.fragment = v.fragment;
                updated.push_back(added);
            }
            std::sort(updated.begin(), updated.end(), [](const Extent& a, const Extent& b) {
                return a.begin < b.begin;
            });
            inode.extents.swap(updated);
        }
    }
    return true;
}

bool Jffs2Reader::resolve(const std::string& path, std::uint32_t* ino) const {
    if (!valid_ || !ino) return false;
    *ino = 1;
    std::size_t pos = 0;
    while (pos < path.size()) {
        while (pos < path.size() && path[pos] == '/') ++pos;
        if (pos == path.size()) break;
        const std::size_t end = path.find('/', pos);
        const std::string name = path.substr(pos, end == std::string::npos ? end : end - pos);
        const auto dir = directories_.find(*ino);
        if (dir == directories_.end()) return false;
        const auto item = dir->second.find(name);
        if (item == dir->second.end() || !item->second.ino) return false;
        *ino = item->second.ino;
        pos = end == std::string::npos ? path.size() : end + 1;
    }
    return true;
}

std::vector<DiscEntry> Jffs2Reader::list(const std::string& path) const {
    std::vector<DiscEntry> out;
    std::uint32_t ino = 0;
    if (!resolve(path, &ino)) return out;
    const auto dir = directories_.find(ino);
    if (dir == directories_.end()) return out;
    for (const auto& item : dir->second) {
        const auto node = inodes_.find(item.second.ino);
        if (!item.second.ino || node == inodes_.end()) continue;
        const bool directory = (node->second.mode & 0170000) == 0040000;
        DiscEntry entry(item.first, directory, directory ? 0 : node->second.size);
        const unsigned kind = node->second.mode & 0170000;
        if (!directory && kind != 0100000 && kind != 0120000) entry.type = "JFFS2_SPECIAL";
        out.push_back(entry);
    }
    return out;
}

ByteStorePtr Jffs2Reader::openFile(const std::string& path) const {
    std::uint32_t ino = 0;
    if (!resolve(path, &ino)) return {};
    const auto node = inodes_.find(ino);
    if (node == inodes_.end()) return {};
    const unsigned kind = node->second.mode & 0170000;
    if (kind != 0100000 && kind != 0120000) return {};
    return std::make_shared<Jffs2FileStore>(image_, node->second.size, node->second.extents);
}

}  // namespace fs
}  // namespace peare

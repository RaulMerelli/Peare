#include "F2fsReader.h"

#include "../compression/Lz4Block.h"
#include "../compression/Lzo1x.h"
#include "../compression/third_party/zstd/zstd.h"

#include <algorithm>
#include <limits>

namespace peare {
namespace fs {
namespace {

const std::uint32_t kMagic = 0xf2f52010u;
const std::uint32_t kCompressed = 0xfffffffeu;
const std::uint32_t kNew = 0xffffffffu;
const unsigned kBlock = 4096;
const unsigned kDirect = 1018;

std::uint16_t le16(const std::uint8_t* p) {
    return p[0] | (std::uint16_t(p[1]) << 8);
}
std::uint32_t le32(const std::uint8_t* p) {
    return le16(p) | (std::uint32_t(le16(p + 2)) << 16);
}
std::uint64_t le64(const std::uint8_t* p) {
    return le32(p) | (std::uint64_t(le32(p + 4)) << 32);
}
std::uint32_t checksum(const std::uint8_t* p, std::size_t n) {
    std::uint32_t crc = kMagic;
    for (std::size_t i = 0; i < n; ++i) {
        crc ^= p[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    return crc;
}
bool readAt(const ByteStorePtr& image, std::uint64_t pos, std::uint8_t* out, int count) {
    return image && pos <= std::uint64_t(std::numeric_limits<std::int64_t>::max()) &&
        image->readExactlyChecked(static_cast<std::int64_t>(pos), out, count);
}
bool superPrefixValid(const std::uint8_t* b) {
    return le32(b) == kMagic && le32(b + 16) == 12 && le32(b + 20) == 9;
}
bool superValid(const std::uint8_t* b) {
    return superPrefixValid(b) && (!(le32(b + 2180) & 0x800) ||
        (le32(b + 32) == 3068 && checksum(b, 3068) == le32(b + 3068)));
}
bool checkpointValid(const std::uint8_t* b) {
    const unsigned off = le32(b + 164);
    if (off < 192 || off > kBlock - 4) return false;
    std::uint32_t crc = checksum(b, off);
    if (off < kBlock - 4) {
        for (unsigned i = off + 4; i < kBlock; ++i) {
            crc ^= b[i];
            for (unsigned bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
        }
    }
    return crc == le32(b + off);
}
class FileStore final : public IByteStore {
public:
    FileStore(std::int64_t size, std::function<int(std::uint64_t, std::uint8_t*, int)> read)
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

bool F2fsReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    return data && ((size >= 1048 && superPrefixValid(data + 1024)) ||
                    (size >= 5144 && superPrefixValid(data + 5120)));
}

bool F2fsReader::hasHeader(const ByteStorePtr& image) {
    std::uint8_t b[24];
    for (unsigned copy = 0; copy < 2; ++copy)
        if (readAt(image, 1024 + std::uint64_t(copy) * kBlock, b, sizeof(b)) && superPrefixValid(b))
            return true;
    return false;
}

F2fsReader::F2fsReader(ByteStorePtr image, std::vector<ByteStorePtr> devices) : image_(std::move(image)) {
    error_ = "Invalid F2FS superblock";
    std::uint8_t sb[kBlock];
    bool found = false;
    for (unsigned copy = 0; copy < 2; ++copy) {
        if (readAt(image_, 1024 + std::uint64_t(copy) * kBlock, sb, kBlock - 1024) &&
            superValid(sb)) {
            found = true;
            break;
        }
    }
    if (!found) return;
    blocks_ = le64(sb + 36);
    root_ = le32(sb + 96);
    natStart_ = le32(sb + 84);
    mainStart_ = le32(sb + 92);
    features_ = le32(sb + 2180);
    const std::uint32_t cpStart = le32(sb + 76), payload = le32(sb + 1664);
    if (!root_ || !cpStart || !natStart_ || mainStart_ <= natStart_ ||
        blocks_ > std::uint64_t(std::numeric_limits<std::int64_t>::max()) / kBlock ||
        !image_ || image_->capacity() < 0 || payload > 509) return;
    if (features_ & 2) {
        error_ = "Zoned F2FS images require device geometry";
        return;
    }
    if (sb[2201]) {
        std::uint64_t start = 0;
        for (unsigned i = 0; i < 8 && sb[2201 + i * 68]; ++i) {
            const std::uint32_t segments = le32(sb + 2265 + i * 68);
            const std::uint64_t end = start + std::uint64_t(segments) * 512 +
                (i == 0 ? le32(sb + 72) : 0);
            if (!segments || end > blocks_ || end <= start) return;
            Device device = {start, end, i == 0 ? image_ : (i <= devices.size() ? devices[i - 1] : ByteStorePtr())};
            if (!device.store || device.store->capacity() < 0 ||
                (end - start) * kBlock > std::uint64_t(device.store->capacity())) {
                error_ = "Missing or truncated F2FS device";
                return;
            }
            devices_.push_back(device);
            start = end;
        }
        if (devices_.empty() || devices_.size() != devices.size() + 1 ||
            (start - le32(sb + 72)) / 512 < le32(sb + 48)) {
            error_ = "Invalid F2FS device table";
            return;
        }
    } else {
        if (blocks_ * kBlock > std::uint64_t(image_->capacity())) return;
        Device device = {0, blocks_, image_};
        devices_.push_back(device);
    }
    std::uint64_t best = 0;
    std::uint32_t bestStart = 0, summary = 0;
    unsigned bestFlags = 0;
    for (unsigned copy = 0; copy < 2; ++copy) {
        const std::uint64_t start = std::uint64_t(cpStart) + copy * 512;
        std::uint8_t cp[kBlock], tail[kBlock];
        if (!readAt(image_, start * kBlock, cp, kBlock) || !checkpointValid(cp)) continue;
        const unsigned total = le32(cp + 136), sum = le32(cp + 140);
        if (total < 2 || total > 512 || sum <= payload || sum >= total ||
            !readAt(image_, (start + total - 1) * kBlock, tail, kBlock) ||
            !checkpointValid(tail) || le64(cp) != le64(tail)) continue;
        const unsigned flags = le32(cp + 132), sitBytes = le32(cp + 156), natBytes = le32(cp + 160);
        const std::uint64_t bitmapOffset = (flags & 0x400) ? 196 : (payload ? 192 : 192ull + sitBytes);
        if (!natBytes || bitmapOffset + natBytes > std::uint64_t(payload + 1) * kBlock ||
            (!(flags & 0x400) && !payload && bitmapOffset + natBytes > le32(cp + 164)) ||
            natBytes > 16 * 1024 * 1024) continue;
        if (bestStart && static_cast<std::int64_t>(le64(cp) - best) <= 0) continue;
        std::vector<std::uint8_t> bitmap(natBytes);
        if (!readAt(image_, start * kBlock + bitmapOffset, bitmap.data(), static_cast<int>(natBytes))) continue;
        std::uint32_t summaryBlock = 0;
        std::uint64_t summaryAddress = 0;
        if (flags & 4) {
            summaryAddress = start + sum;
        } else {
            const unsigned summaries = (flags & 0x21) ? 6 : 3;
            if (total <= summaries) continue;
            summaryAddress = start + total - summaries - 1;
        }
        if (summaryAddress >= blocks_ || summaryAddress > 0xffffffffu || start > 0xffffffffu) continue;
        summaryBlock = static_cast<std::uint32_t>(summaryAddress);
        best = le64(cp);
        bestStart = static_cast<std::uint32_t>(start);
        summary = summaryBlock;
        bestFlags = flags;
        natBitmap_.swap(bitmap);
    }
    error_ = "No valid F2FS checkpoint";
    if (!bestStart) return;
    std::uint8_t sum[kBlock];
    if (!readBlock(summary, sum)) return;
    const unsigned off = (bestFlags & 4) ? 0 : 3584;
    const unsigned count = le16(sum + off);
    if (count > 38) return;
    for (unsigned i = 0; i < count; ++i) {
        const std::uint8_t* entry = sum + off + 2 + i * 13;
        journal_[le32(entry)] = le32(entry + 9);
    }
    Inode root;
    error_ = "Invalid F2FS root inode";
    if (!inode(root_, &root) || (root.mode & 0170000) != 0040000) return;
    valid_ = true;
    error_.clear();
}

bool F2fsReader::readBlock(std::uint32_t block, std::uint8_t* out) const {
    return readData(block, 0, out, kBlock);
}

bool F2fsReader::readData(std::uint32_t block, unsigned offset, std::uint8_t* out, int count) const {
    if (offset >= kBlock || count < 0 || unsigned(count) > kBlock - offset) return false;
    for (const Device& device : devices_) {
        if (block >= device.start && block < device.end)
            return readAt(device.store, (std::uint64_t(block) - device.start) * kBlock + offset, out, count);
    }
    return false;
}

bool F2fsReader::node(std::uint32_t nid, std::uint32_t owner, std::uint8_t* out) const {
    if (!nid) return false;
    std::uint32_t block = 0;
    const auto j = journal_.find(nid);
    if (j != journal_.end()) {
        block = j->second;
    } else {
        const unsigned index = nid / 455;
        if (index / 8 >= natBitmap_.size()) return false;
        const bool alternate = (natBitmap_[index / 8] & (0x80 >> (index % 8))) != 0;
        const std::uint64_t natBlock = std::uint64_t(natStart_) + (index / 512) * 1024 +
            index % 512 + (alternate ? 512 : 0);
        std::uint8_t entry[9];
        if (natBlock >= mainStart_ || natBlock > 0xffffffffu ||
            !readData(static_cast<std::uint32_t>(natBlock), (nid % 455) * 9, entry, 9))
            return false;
        block = le32(entry + 5);
    }
    return block >= mainStart_ && readBlock(block, out) && le32(out + 4072) == nid &&
        le32(out + 4076) == (owner ? owner : nid);
}

bool F2fsReader::inode(std::uint32_t nid, Inode* out) const {
    if (!node(nid, 0, out->block)) return false;
    out->nid = nid;
    out->mode = le16(out->block);
    out->advise = out->block[2];
    out->inlineFlags = out->block[3];
    out->size = le64(out->block + 16);
    if (out->size > std::uint64_t(std::numeric_limits<std::int64_t>::max())) return false;
    out->extra = (out->inlineFlags & 0x20) ? le16(out->block + 360) : 0;
    if (out->extra % 4 || out->extra > 923 * 4) return false;
    out->xattr = (out->inlineFlags & 5) ? 50 : 0;
    if ((features_ & 0x40) && (out->inlineFlags & 0x20) && out->extra >= 4)
        out->xattr = le16(out->block + 362);
    if (out->extra / 4 + out->xattr > 923) return false;
    out->addresses = 923 - out->extra / 4 - out->xattr;
    if ((features_ & 0x2000) && (out->mode & 0170000) == 0100000 && (le32(out->block + 80) & 4)) {
        if (out->extra < 36) return false;
        const unsigned log = out->block[393];
        if (log < 2 || log > 8) return false;
        out->addresses &= ~((1u << log) - 1);
    }
    return true;
}

bool F2fsReader::address(const Inode& ino, std::uint64_t index, std::uint32_t* block,
                         std::uint64_t* next) const {
    const std::uint64_t original = index;
    if (next) *next = index + 1;
    if (index < ino.addresses) {
        *block = le32(ino.block + 360 + ino.extra + index * 4);
        return true;
    }
    index -= ino.addresses;
    const unsigned leaf = ((features_ & 0x2000) && (ino.mode & 0170000) == 0100000 && (le32(ino.block + 80) & 4) &&
                           ino.extra >= 36) ? (kDirect & ~((1u << ino.block[393]) - 1)) : kDirect;
    unsigned slot = 0, depth = 1;
    if (index < 2ull * leaf) {
        slot = unsigned(index / leaf);
        index %= leaf;
    } else {
        index -= 2ull * leaf;
        depth = 2;
        const std::uint64_t indirect = std::uint64_t(kDirect) * leaf;
        if (index < 2 * indirect) {
            slot = 2 + unsigned(index / indirect);
            index %= indirect;
        } else {
            index -= 2 * indirect;
            if (index >= indirect * kDirect) return false;
            slot = 4;
            depth = 3;
        }
    }
    std::uint32_t nid = le32(ino.block + 4052 + slot * 4);
    std::uint8_t data[kBlock];
    while (depth) {
        std::uint64_t divisor = leaf;
        for (unsigned d = 2; d < depth; ++d) divisor *= kDirect;
        if (depth == 1) divisor = 1;
        if (!nid) {
            const std::uint64_t span = depth == 1 ? leaf : divisor * kDirect;
            if (next) *next = original + span - index % span;
            *block = 0;
            return true;
        }
        if (!node(nid, ino.nid, data)) return false;
        const unsigned indexInNode = unsigned(index / divisor);
        if (indexInNode >= kDirect) return false;
        nid = le32(data + indexInNode * 4);
        index %= divisor;
        --depth;
    }
    *block = nid;
    return true;
}

namespace {

std::string displayName(const std::uint8_t* p, unsigned len, bool encrypted) {
    std::string name;
    const char* hex = "0123456789ABCDEF";
    for (unsigned i = 0; i < len; ++i) {
        const unsigned c = p[i];
        if (!encrypted && c >= 0xc2) {
            const unsigned n = c < 0xe0 ? 2 : (c < 0xf0 ? 3 : (c <= 0xf4 ? 4 : 0));
            bool valid = n && n <= len - i;
            for (unsigned j = 1; valid && j < n; ++j) valid = (p[i + j] & 0xc0) == 0x80;
            if (valid && ((c == 0xe0 && p[i + 1] < 0xa0) || (c == 0xed && p[i + 1] >= 0xa0) ||
                          (c == 0xf0 && p[i + 1] < 0x90) || (c == 0xf4 && p[i + 1] >= 0x90))) valid = false;
            if (valid) {
                name.append(reinterpret_cast<const char*>(p + i), n);
                i += n - 1;
                continue;
            }
        }
        if (encrypted || c < 32 || c >= 127 || c == '%' || c == '/' || c == '\\') {
            name += '%';
            name += hex[c >> 4];
            name += hex[c & 15];
        } else {
            name += static_cast<char>(c);
        }
    }
    return name;
}

}  // namespace

bool F2fsReader::entries(const Inode& dir, std::vector<DiscEntry>* out,
                         const std::string* find, std::uint32_t* nid) const {
    if ((dir.mode & 0170000) != 0040000) return false;
    const bool encrypted = (dir.advise & 4) != 0;
    bool malformed = false;
    const auto scan = [&](const std::uint8_t* data, unsigned size, bool inlined) -> bool {
        const unsigned slots = inlined ? (8 * size) / (8 * 19 + 1) : 214;
        if (!slots || size < slots * 19 + (slots + 7) / 8) { malformed = true; return false; }
        const unsigned entryOffset = inlined ? size - slots * 19 : 30;
        const unsigned nameOffset = entryOffset + slots * 11;
        for (unsigned i = 0; i < slots;) {
            if (!(data[i / 8] & (1u << (i % 8)))) { ++i; continue; }
            const std::uint8_t* entry = data + entryOffset + i * 11;
            const unsigned len = le16(entry + 8);
            const unsigned span = (len + 7) / 8;
            if (!len || len > 255 || span > slots - i) { malformed = true; return false; }
            for (unsigned j = 0; j < span; ++j)
                if (!(data[(i + j) / 8] & (1u << ((i + j) % 8)))) { malformed = true; return false; }
            const std::uint8_t* bytes = data + nameOffset + i * 8;
            const std::string raw(reinterpret_cast<const char*>(bytes), len);
            const std::uint32_t child = le32(entry + 4);
            i += span;
            if (raw == "." || raw == "..") continue;
            const std::string name = displayName(bytes, len, encrypted);
            if (find) {
                if (*find == name) { *nid = child; return true; }
            } else {
                Inode nodeInfo;
                if (!inode(child, &nodeInfo)) { malformed = true; return false; }
                const unsigned kind = nodeInfo.mode & 0170000;
                DiscEntry item(name, kind == 0040000, kind == 0040000 ? 0 : static_cast<std::int64_t>(nodeInfo.size));
                if (!item.isDirectory && (nodeInfo.advise & 4)) item.type = "F2FS_ENCRYPTED";
                else if (kind != 0040000 && kind != 0100000 && kind != 0120000) item.type = "F2FS_SPECIAL";
                out->push_back(std::move(item));
            }
        }
        return false;
    };
    if (dir.inlineFlags & 4) {
        const unsigned start = 360 + dir.extra + 4, end = 4052 - dir.xattr * 4;
        if (start > end) return false;
        const bool found = scan(dir.block + start, end - start, true);
        return !malformed && (found || !find);
    }
    const std::uint64_t count = (dir.size + kBlock - 1) / kBlock;
    for (std::uint64_t i = 0; i < count;) {
        std::uint32_t block;
        std::uint64_t next;
        if (!address(dir, i, &block, &next)) return false;
        i = next;
        if (!block || block == kNew) continue;
        std::uint8_t data[kBlock];
        if (block < mainStart_ || !readBlock(block, data)) return false;
        const bool found = scan(data, kBlock, false);
        if (malformed) return false;
        if (found && find) return true;
    }
    return !find;
}

bool F2fsReader::resolve(const std::string& path, Inode* out) const {
    if (!valid_ || !inode(root_, out)) return false;
    std::size_t pos = 0;
    while (pos < path.size()) {
        while (pos < path.size() && path[pos] == '/') ++pos;
        if (pos == path.size()) break;
        const std::size_t end = path.find('/', pos);
        const std::string part = path.substr(pos, end == std::string::npos ? end : end - pos);
        std::uint32_t child = 0;
        if (!entries(*out, nullptr, &part, &child) || !inode(child, out)) return false;
        pos = end == std::string::npos ? path.size() : end + 1;
    }
    return true;
}

std::vector<DiscEntry> F2fsReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    Inode dir;
    if (!resolve(path, &dir) || !entries(dir, &result, nullptr, nullptr)) result.clear();
    return result;
}

ByteStorePtr F2fsReader::openFile(const std::string& path) const {
    Inode file;
    if (!resolve(path, &file) || (file.advise & 4)) return {};
    const unsigned kind = file.mode & 0170000;
    if (kind != 0100000 && kind != 0120000) return {};
    const std::shared_ptr<const F2fsReader> reader = shared_from_this();
    return std::make_shared<FileStore>(static_cast<std::int64_t>(file.size),
        [reader, file](std::uint64_t pos, std::uint8_t* dst, int count) {
            return reader->readNode(file, pos, dst, count);
        });
}

int F2fsReader::readNode(const Inode& file, std::uint64_t pos, std::uint8_t* dst, int count) const {
    if (pos >= file.size || count <= 0) return 0;
    count = static_cast<int>(std::min<std::uint64_t>(count, file.size - pos));
    if (file.inlineFlags & 2) {
        const unsigned start = 360 + file.extra + 4, end = 4052 - file.xattr * 4;
        if (start > end || file.size > end - start) return 0;
        std::copy_n(file.block + start + static_cast<unsigned>(pos), count, dst);
        return count;
    }
    const bool compressed = (features_ & 0x2000) && (le32(file.block + 80) & 4) && file.extra >= 36;
    const unsigned cluster = compressed ? 1u << file.block[393] : 1;
    int done = 0;
    while (done < count) {
        const std::uint64_t at = pos + done, index = at / kBlock;
        const std::uint64_t base = index - index % cluster;
        const unsigned within = unsigned(at % (std::uint64_t(cluster) * kBlock));
        std::uint32_t first;
        if (!address(file, base, &first)) break;
        if (first == kCompressed) {
            if (!compressed) break;
            std::vector<std::uint8_t> packed;
            for (unsigned i = 1; i < cluster; ++i) {
                std::uint32_t block;
                if (!address(file, base + i, &block)) return done;
                if (!block || block == kNew) break;
                if (block == kCompressed || block < mainStart_) return done;
                const std::size_t old = packed.size();
                packed.resize(old + kBlock);
                if (!readBlock(block, packed.data() + old)) return done;
            }
            if (packed.size() < 24) break;
            const unsigned length = le32(packed.data());
            if (length > packed.size() - 24) break;
            if ((le16(file.block + 394) & 1) && checksum(packed.data() + 24, length) != le32(packed.data() + 4))
                break;
            const std::size_t expanded = std::size_t(cluster) * kBlock;
            const unsigned algo = file.block[392];
            std::vector<std::uint8_t> decoded;
            bool ok = false;
            if (algo == 0 || algo == 3) {
                decoded = compression::decompressLzo1xBlock(
                    std::vector<std::uint8_t>(packed.begin() + 24, packed.begin() + 24 + length),
                    expanded, algo == 3);
                ok = decoded.size() == expanded;
            } else if (algo == 1) {
                ok = decompressLz4Block(packed.data() + 24, length, &decoded, expanded);
            } else if (algo == 2) {
                decoded.resize(expanded);
                const std::size_t n = ZSTD_decompress(decoded.data(), expanded, packed.data() + 24, length);
                ok = !ZSTD_isError(n) && n == expanded;
            }
            if (!ok) break;
            const int n = static_cast<int>(std::min<std::size_t>(count - done, expanded - within));
            std::copy_n(decoded.data() + within, n, dst + done);
            done += n;
        } else {
            std::uint32_t block = first;
            if (index != base && !address(file, index, &block)) break;
            const unsigned off = unsigned(at % kBlock);
            const int n = static_cast<int>(std::min<unsigned>(count - done, kBlock - off));
            if (!block || block == kNew) std::fill_n(dst + done, n, std::uint8_t(0));
            else if (block == kCompressed || block < mainStart_ ||
                     !readData(block, off, dst + done, n)) break;
            done += n;
        }
    }
    return done;
}

}  // namespace fs
}  // namespace peare

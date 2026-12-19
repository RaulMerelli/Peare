#include "ErofsReader.h"

#include "../compression/Lz4Block.h"
#include "../compression/LzmaDecoder.h"
#include "../compression/third_party/lzma/LzmaDec.h"
#include "../compression/third_party/zstd/zstd.h"
#include "../../common/compression/DeflateDecoder.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <limits>
#include <set>
#include <utility>

namespace peare {
namespace fs {
namespace {

std::uint16_t u16(const std::uint8_t* p) {
    return p[0] | (std::uint16_t(p[1]) << 8);
}
std::uint32_t u32(const std::uint8_t* p) {
    return u16(p) | (std::uint32_t(u16(p + 2)) << 16);
}
std::uint64_t u64(const std::uint8_t* p) {
    return u32(p) | (std::uint64_t(u32(p + 4)) << 32);
}
std::uint64_t alignTo(std::uint64_t n, unsigned a) { return (n + a - 1) & ~std::uint64_t(a - 1); }
bool readAt(const ByteStorePtr& image, std::uint64_t pos, std::uint8_t* p, int count) {
    return image && pos <= std::uint64_t(std::numeric_limits<std::int64_t>::max()) &&
        image->readExactlyChecked(static_cast<std::int64_t>(pos), p, count);
}

class ErofsFileStore final : public IByteStore {
public:
    ErofsFileStore(std::int64_t size, std::function<int(std::uint64_t, std::uint8_t*, int)> read)
        : size_(size), read_(std::move(read)) {}
    std::int64_t capacity() const override { return size_; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (pos < 0 || count <= 0 || pos >= size_ || !dst) return 0;
        return read_(std::uint64_t(pos), dst, static_cast<int>(std::min<std::int64_t>(count, size_ - pos)));
    }
private:
    std::int64_t size_;
    std::function<int(std::uint64_t, std::uint8_t*, int)> read_;
};

bool decodeLegacyLz4(const std::vector<std::uint8_t>& input, std::size_t length, bool partial,
                     std::vector<std::uint8_t>* output) {
    output->clear();
    std::size_t pos = 0;
    const auto extend = [&](std::size_t* size) {
        unsigned value;
        do {
            if (pos >= input.size()) return false;
            value = input[pos++];
            if (value > std::numeric_limits<std::size_t>::max() - *size) return false;
            *size += value;
        } while (value == 255);
        return true;
    };
    while (pos < input.size() && output->size() < length) {
        const unsigned token = input[pos++];
        std::size_t literals = token >> 4;
        if (literals == 15 && !extend(&literals)) return false;
        if (partial) literals = std::min(literals, length - output->size());
        if (literals > input.size() - pos || literals > length - output->size()) return false;
        output->insert(output->end(), input.begin() + pos, input.begin() + pos + literals);
        pos += literals;
        if (output->size() == length) break;
        if (input.size() - pos < 2) return false;
        const unsigned distance = u16(input.data() + pos);
        pos += 2;
        if (!distance || distance > output->size()) return false;
        std::size_t match = (token & 15) + 4;
        if ((token & 15) == 15 && !extend(&match)) return false;
        if (partial) match = std::min(match, length - output->size());
        if (match > length - output->size()) return false;
        for (std::size_t i = 0; i < match; ++i) output->push_back((*output)[output->size() - distance]);
    }
    return output->size() == length && (partial ||
        std::find_if(input.begin() + pos, input.end(), [](std::uint8_t b) { return b != 0; }) == input.end());
}

void* lzmaAlloc(ISzAllocPtr, size_t size) { return std::malloc(size); }
void lzmaFree(ISzAllocPtr, void* p) { std::free(p); }

bool decodeCluster(unsigned algorithm, bool zeroPadding, bool partial, std::vector<std::uint8_t> input, std::size_t length,
                   std::vector<std::uint8_t>* output) {
    if (algorithm == 0 && !zeroPadding) return decodeLegacyLz4(input, length, partial, output);
    std::size_t first = 0;
    while (first < input.size() && input[first] == 0) ++first;
    if (first == input.size()) return false;
    const std::uint8_t* data = input.data() + first;
    const std::size_t size = input.size() - first;
    if (algorithm == 0) {
        if (partial) return decodeLegacyLz4(std::vector<std::uint8_t>(data, data + size), length, true, output);
        return decompressLz4Block(data, size, output, length);
    }
    if (algorithm == 1) {
        std::uint8_t properties[5] = {std::uint8_t(~data[0]), 0, 0, 0, 0};
        const std::uint32_t dict = static_cast<std::uint32_t>(std::max<std::size_t>(4096, length));
        for (unsigned i = 0; i < 4; ++i) properties[i + 1] = std::uint8_t(dict >> (8 * i));
        std::vector<std::uint8_t> stream(data, data + size);
        stream[0] = 0;
        if (partial) {
            const ISzAlloc alloc = {lzmaAlloc, lzmaFree};
            output->resize(length);
            SizeT outSize = length, inSize = size;
            ELzmaStatus status = LZMA_STATUS_NOT_SPECIFIED;
            return LzmaDecode(output->data(), &outSize, stream.data(), &inSize, properties, 5,
                              LZMA_FINISH_ANY, &status, &alloc) == SZ_OK && outSize == length;
        }
        return compression::decodeLzmaRaw(stream.data(), stream.size(), properties, 5, length, output);
    }
    if (algorithm == 2 && partial) return compression::inflateRawPrefix(data, size, length, output);
    output->resize(length);
    if (algorithm == 2)
        return compression::inflateRawExactToBuffer(data, size, length, output->data());
    if (algorithm == 3) {
        if (partial) {
            ZSTD_DCtx* ctx = ZSTD_createDCtx();
            if (!ctx) return false;
            ZSTD_inBuffer in = {data, size, 0};
            ZSTD_outBuffer out = {output->data(), length, 0};
            const std::size_t ret = ZSTD_decompressStream(ctx, &out, &in);
            ZSTD_freeDCtx(ctx);
            return !ZSTD_isError(ret) && out.pos == length;
        }
        const std::size_t n = ZSTD_decompress(output->data(), length, data, size);
        return !ZSTD_isError(n) && n == length;
    }
    return false;
}

}  // namespace

bool ErofsReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    return data && size >= 1028 && u32(data + 1024) == 0xe0f5e1e2u;
}

bool ErofsReader::hasHeader(const ByteStorePtr& image) {
    std::uint8_t magic[4];
    return readAt(image, 1024, magic, 4) && u32(magic) == 0xe0f5e1e2u;
}

ErofsReader::ErofsReader(ByteStorePtr image, std::vector<ByteStorePtr> devices) : image_(std::move(image)) {
    const auto volume = std::dynamic_pointer_cast<ErofsVolumeStore>(image_);
    if (devices.empty() && volume) devices = volume->devices();
    std::uint8_t sb[144] = {};
    if (!hasHeader(image_) || !readAt(image_, 1024, sb, 128)) {
        error_ = "Invalid EROFS superblock";
        return;
    }
    blockBits_ = sb[12];
    features_ = u32(sb + 80);
    if (blockBits_ < 9 || blockBits_ > 16 || (features_ & ~0x1ffu)) {
        error_ = "Unsupported EROFS block size or features";
        return;
    }
    meta_ = std::uint64_t(u32(sb + 40)) << blockBits_;
    packed_ = u64(sb + 96);
    if ((features_ & 8) && u16(sb + 86)) {
        const unsigned n = u16(sb + 86);
        const std::uint64_t table = std::uint64_t(u16(sb + 88)) * 128;
        for (unsigned i = 0; i < n; ++i) {
            std::uint8_t slot[128];
            if (!readAt(image_, table + std::uint64_t(i) * 128, slot, 128)) {
                error_ = "Invalid EROFS device table";
                return;
            }
            Device dev;
            const std::uint64_t blocks = u32(slot + 64) | ((features_ & 0x80) ? std::uint64_t(u32(slot + 72)) << 32 : 0);
            const std::uint64_t start = u32(slot + 68) | ((features_ & 0x80) ? std::uint64_t(u16(slot + 76)) << 32 : 0);
            if (blocks > (std::numeric_limits<std::uint64_t>::max() >> blockBits_)) {
                error_ = "Invalid EROFS device size";
                return;
            }
            dev.size = blocks << blockBits_;
            dev.start = start << blockBits_;
            if (i < devices.size()) dev.store = devices[i];
            devices_.push_back(dev);
        }
    }
    if (features_ & 0x100u) {
        Inode box;
        if (sb[13] < 1 || !readAt(image_, 1024, sb, 144) ||
            !u64(sb + 128) || (u64(sb + 128) >> 63) || !inode(u64(sb + 128), &box)) {
            error_ = "Invalid EROFS metadata box";
            return;
        }
        metabox_ = contents(box, 0);
    }
    dirBits_ = sb[90] ? sb[90] : blockBits_;
    if (dirBits_ < 9 || dirBits_ > blockBits_) {
        error_ = "Invalid EROFS directory block size";
        return;
    }
    root_ = u16(sb + 14);
    if ((features_ & 0x80u) && sb[13] && readAt(image_, 1024, sb, 144) && u64(sb + 112))
        root_ = u64(sb + 112);
    Inode root;
    if (!inode(root_, &root) || (root.mode & 0170000) != 0040000 || !root.size ||
        !entries(root, nullptr, "", nullptr, true)) {
        error_ = "Invalid EROFS root inode";
        return;
    }
    valid_ = true;
}

bool ErofsReader::inode(std::uint64_t nid, Inode* out) const {
    const bool box = (nid >> 63) != 0;
    const std::uint64_t index = nid & ~(std::uint64_t(1) << 63);
    const std::uint64_t base = box ? 0 : meta_;
    if (!out || (box && !metabox_) || index > (std::numeric_limits<std::uint64_t>::max() - base) / 32)
        return false;
    const std::uint64_t pos = base + index * 32;
    std::uint8_t b[64] = {};
    if (!readMetadata(box, pos, b, 32)) return false;
    const unsigned format = u16(b), size = (format & 1) ? 64 : 32;
    if ((format & ~31u) || ((format >> 1) & 7) > 4 ||
        (size == 64 && !readMetadata(box, pos, b, 64))) return false;
    const unsigned xattrs = u16(b + 2);
    out->nid = nid;
    out->pos = pos;
    out->metabox = box;
    out->mode = u16(b + 4);
    out->layout = (format >> 1) & 7;
    out->size = size == 64 ? u64(b + 8) : u32(b + 8);
    if (out->size > std::uint64_t(std::numeric_limits<std::int64_t>::max())) return false;
    out->data = u32(b + 16);
    if (size == 64 || ((out->mode & 0170000) != 0040000 && (format & 16)))
        out->data |= std::uint64_t(u16(b + 6)) << 32;
    out->end = pos + size + (xattrs ? 12 + std::uint64_t(xattrs - 1) * 4 : 0);
    return true;
}

bool ErofsReader::readMetadata(bool box, std::uint64_t pos, std::uint8_t* dst, int count) const {
    if (!box) return readAt(image_, pos, dst, count);
    return metabox_ && pos <= std::uint64_t(std::numeric_limits<std::int64_t>::max()) &&
        metabox_->readExactlyChecked(static_cast<std::int64_t>(pos), dst, count);
}

bool ErofsReader::readData(unsigned device, std::uint64_t pos, std::uint8_t* dst, int count) const {
    if (device) {
        if (device > devices_.size()) return false;
        const Device& dev = devices_[device - 1];
        return pos <= dev.size && std::uint64_t(count) <= dev.size - pos && readAt(dev.store, pos, dst, count);
    }
    for (const Device& dev : devices_) {
        if (dev.start && pos >= dev.start && pos - dev.start < dev.size)
            return std::uint64_t(count) <= dev.size - (pos - dev.start) &&
                readAt(dev.store, pos - dev.start, dst, count);
    }
    return readAt(image_, pos, dst, count);
}

bool ErofsReader::entries(const Inode& dir, std::vector<DiscEntry>* out,
                          const std::string& find, std::uint64_t* nid, bool firstBlockOnly) const {
    if ((dir.mode & 0170000) != 0040000) return false;
    const std::uint64_t block = std::uint64_t(1) << dirBits_;
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(block));
    std::set<std::string> seen;
    for (std::uint64_t pos = 0; pos < dir.size; pos += block) {
        const unsigned n = static_cast<unsigned>(std::min(block, dir.size - pos));
        if (readNode(dir, pos, buf.data(), n, 0) != static_cast<int>(n) || n < 12) return false;
        const unsigned names = u16(buf.data() + 8);
        if (names < 12 || names > n || names % 12) return false;
        for (unsigned i = 0; i < names; i += 12) {
            const unsigned start = u16(buf.data() + i + 8);
            unsigned end = i + 12 < names ? u16(buf.data() + i + 20) : n;
            if (start < names || end <= start || end > n) return false;
            if (i + 12 == names) {
                const auto zero = std::find(buf.begin() + start, buf.begin() + end, std::uint8_t(0));
                end = static_cast<unsigned>(zero - buf.begin());
            }
            if (end <= start || end - start > 255) return false;
            const std::string name(reinterpret_cast<const char*>(buf.data() + start), end - start);
            if (name == "." || name == "..") continue;
            if (name.find('/') != std::string::npos || name.find('\0') != std::string::npos ||
                !seen.insert(name).second) return false;
            const std::uint64_t child = u64(buf.data() + i);
            if (nid && name == find) { *nid = child; return true; }
            if (out) {
                Inode node;
                if (!inode(child, &node)) return false;
                const unsigned kind = node.mode & 0170000;
                DiscEntry entry(name, kind == 0040000, kind == 0040000 ? 0 : static_cast<std::int64_t>(node.size));
                if (kind != 0040000 && kind != 0100000 && kind != 0120000) entry.type = "EROFS_SPECIAL";
                out->push_back(entry);
            }
        }
        if (firstBlockOnly) break;
    }
    return nid == nullptr;
}

bool ErofsReader::resolve(const std::string& path, Inode* out) const {
    if (!valid_ || !inode(root_, out)) return false;
    std::size_t start = 0;
    while (start < path.size()) {
        while (start < path.size() && path[start] == '/') ++start;
        if (start == path.size()) break;
        const std::size_t end = path.find('/', start);
        const std::string name = path.substr(start, end - start);
        if (name == "." || name == "..") return false;
        std::uint64_t child = 0;
        if (!entries(*out, nullptr, name, &child) || !inode(child, out)) return false;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return true;
}

std::vector<DiscEntry> ErofsReader::list(const std::string& path) const {
    Inode node;
    std::vector<DiscEntry> result;
    if (!resolve(path, &node) || !entries(node, &result, "", nullptr)) result.clear();
    return result;
}

ByteStorePtr ErofsReader::contents(const Inode& node, unsigned depth) const {
    if (depth > 2 || node.size > std::uint64_t(std::numeric_limits<std::int64_t>::max())) return {};
    const ErofsReader reader(*this);
    return std::make_shared<ErofsFileStore>(static_cast<std::int64_t>(node.size),
        [reader, node, depth](std::uint64_t pos, std::uint8_t* dst, int count) {
            return reader.readNode(node, pos, dst, count, depth);
        });
}

ByteStorePtr ErofsReader::openFile(const std::string& path) const {
    Inode node;
    if (!resolve(path, &node)) return {};
    const unsigned kind = node.mode & 0170000;
    if (kind != 0100000 && kind != 0120000) return {};
    return contents(node, 0);
}

int ErofsReader::readNode(const Inode& node, std::uint64_t offset, std::uint8_t* dst,
                          int count, unsigned depth) const {
    if (depth > 2 || offset >= node.size || count <= 0) return 0;
    if (node.layout == 1 || node.layout == 3)
        return readCompressed(node, offset, dst, count, depth) ? count : 0;
    const std::uint64_t block = std::uint64_t(1) << blockBits_;
    const std::uint64_t want = std::min<std::uint64_t>(count, node.size - offset);
    std::uint64_t done = 0;
    while (done < want) {
        const std::uint64_t at = offset + done;
        std::uint64_t physical = 0, available = want - done;
        bool hole = false;
        unsigned device = 0;
        if (node.layout == 0 || node.layout == 2) {
            const std::uint64_t tail = node.layout == 2 ? node.size % block : 0;
            const std::uint64_t split = node.size - tail;
            if (at >= split && tail) physical = node.end + at - split;
            else {
                hole = node.data == 0xffffffffffffull ||
                    (!(features_ & 0x80) && node.data == 0xffffffffu);
                if (node.data > (std::numeric_limits<std::uint64_t>::max() - at) / block) break;
                physical = node.data * block + at;
                available = std::min(available, split - at);
            }
        } else if (node.layout == 4) {
            const unsigned format = static_cast<unsigned>(node.data & 0xffff);
            if ((format & ~0x7fu) || (format & 31) + blockBits_ >= 63) break;
            const std::uint64_t chunk = block << (format & 31);
            const unsigned unit = (format & 32) ? 8 : 4;
            const std::uint64_t index = alignTo(node.end, unit) + (at / chunk) * unit;
            std::uint8_t b[8];
            if (!readMetadata(node.metabox, index, b, unit)) break;
            std::uint64_t address = unit == 8 ? u32(b + 4) : u32(b);
            if (unit == 8 && (format & 64)) address |= std::uint64_t(u16(b)) << 32;
            if (unit == 8 && !devices_.empty()) {
                unsigned mask = 1;
                while (mask < devices_.size()) mask = (mask << 1) | 1;
                device = u16(b + 2) & mask;
            }
            hole = (address & 0xffffffffu) == 0xffffffffu &&
                (!(format & 64) || (address >> 32) == 0xffff);
            if (address > (std::numeric_limits<std::uint64_t>::max() - at % chunk) / block) break;
            physical = address * block + at % chunk;
            available = std::min(available, chunk - at % chunk);
        } else {
            break;
        }
        const int n = static_cast<int>(available);
        if (hole) std::fill(dst + done, dst + done + n, std::uint8_t(0));
        else if (!(node.layout == 2 && at >= node.size - node.size % block
                       ? readMetadata(node.metabox, physical, dst + done, n)
                       : readData(device, physical, dst + done, n))) break;
        done += n;
    }
    return static_cast<int>(done);
}

bool ErofsReader::readCompressed(const Inode& node, std::uint64_t offset, std::uint8_t* dst,
                                 int count, unsigned depth) const {
    const std::uint64_t headerPos = alignTo(node.end, 8);
    std::uint8_t header[8];
    if (!readMetadata(node.metabox, headerPos, header, 8)) return false;
    const unsigned advise = u16(header + 4);
    if (node.layout == 1 && (advise & 1) && !(header[7] & 0x80))
        return readExtents(node, headerPos, header, offset, dst, count, depth);
    const bool wholeFragment = (header[7] & 0x80) != 0;
    if (wholeFragment) {
        Inode packed;
        const std::uint64_t base = u64(header) & ~(std::uint64_t(1) << 63);
        return packed_ && packed_ != node.nid && depth < 2 && inode(packed_, &packed) &&
            base <= packed.size && offset <= packed.size - base &&
            std::uint64_t(count) <= packed.size - base - offset &&
            readNode(packed, base + offset, dst, count, depth + 1) == count;
    }
    const unsigned bits = blockBits_ + (header[7] & 15);
    if (bits > 20) return false;
    const std::uint64_t cluster = std::uint64_t(1) << bits;
    const std::uint64_t total = (node.size + cluster - 1) / cluster;
    Inode packed;
    const auto fragmentRead = [&](std::uint64_t pos, std::uint8_t* target, int n) {
        return packed_ && packed_ != node.nid && depth < 2 && inode(packed_, &packed) &&
            pos <= packed.size && std::uint64_t(n) <= packed.size - pos &&
            readNode(packed, pos, target, n, depth + 1) == n;
    };
    struct Index {
        unsigned type = 0, within = 0, blocks = 0;
        std::uint64_t physical = 0, next = 0;
        bool partial = false;
    };
    const auto indexAt = [&](std::uint64_t lcn, Index* idx) -> bool {
        if (lcn >= total) return false;
        if (node.layout == 1) {
            const std::uint64_t pos = headerPos + 16 + lcn * 8;
            std::uint8_t b[8];
            if (!readMetadata(node.metabox, pos, b, 8)) return false;
            idx->type = u16(b) & 3;
            idx->partial = (u16(b) & 0x8000) != 0;
            idx->within = u16(b + 2);
            idx->physical = u32(b + 4);
            idx->next = pos + 8;
            if (idx->type == 2 && (u16(b + 4) & 0x800)) idx->blocks = u16(b + 4) & 0x7ff;
            return idx->type == 2 || idx->within < cluster;
        }
        if (bits > 14) return false;
        const std::uint64_t base = headerPos + 8;
        const unsigned initial = unsigned(((32 - base % 32) / 4) & 7);
        const std::uint64_t compact = (advise & 1) && initial < total ? ((total - initial) / 16) * 16 : 0;
        unsigned unit = 4;
        std::uint64_t pos = base;
        if (lcn >= initial) {
            pos += initial * 4;
            lcn -= initial;
            if (lcn < compact) unit = 2;
            else { pos += compact * 2; lcn -= compact; }
        }
        pos += lcn * unit;
        const unsigned entries = unit == 2 ? 16 : 2, packSize = entries * unit;
        const unsigned lobits = std::max(bits, 12u), encoded = (packSize - 4) * 8 / entries;
        if (lobits + 2 > encoded || (unit == 2 && bits > 12)) return false;
        const std::uint64_t pack = pos & ~std::uint64_t(packSize - 1);
        std::uint8_t b[32];
        if (!readMetadata(node.metabox, pack, b, packSize)) return false;
        const int slot = int((pos - pack) / unit);
        const auto unpack = [&](int i, unsigned* type) -> unsigned {
            unsigned val = 0;
            const unsigned start = unsigned(i) * encoded;
            for (unsigned j = 0; j < lobits + 2; ++j)
                val |= unsigned((b[(start + j) / 8] >> ((start + j) % 8)) & 1) << j;
            *type = val >> lobits;
            return val & ((1u << lobits) - 1);
        };
        idx->within = unpack(slot, &idx->type);
        idx->next = pack + packSize;
        if (idx->type == 2) {
            if (idx->within & 0x800) idx->blocks = idx->within & 0x7ff;
            return true;
        }
        if (idx->within >= cluster) return false;
        int i = slot;
        unsigned blocks = (advise & 2) ? 0 : 1;
        while (i > 0) {
            unsigned type = 0;
            const unsigned lo = unpack(--i, &type);
            if (type == 2) {
                if (advise & 2) {
                    if (lo & 0x800) { --i; blocks += lo & 0x7ff; continue; }
                    if (lo <= 1) return false;
                    i -= int(lo) - 2;
                    continue;
                }
                i -= int(lo);
            }
            if (i >= 0) ++blocks;
        }
        idx->physical = std::uint64_t(u32(b + packSize - 4)) + blocks;
        return true;
    };
    const std::uint64_t limit = std::min<std::uint64_t>(count, node.size - offset);
    std::uint64_t done = 0;
    while (done < limit) {
        const std::uint64_t at = offset + done;
        if (node.layout == 1 && (advise & 1)) return false;
        std::uint64_t head = at / cluster;
        Index current;
        if (!indexAt(head, &current)) return false;
        while (current.type == 2 || head * cluster + current.within > at) {
            if (!head || !indexAt(--head, &current)) return false;
        }
        const std::uint64_t start = head * cluster + current.within;
        std::uint64_t end = node.size;
        for (std::uint64_t j = head + 1; j < total; ++j) {
            Index next;
            if (!indexAt(j, &next)) return false;
            if (next.type != 2) { end = std::min(node.size, j * cluster + next.within); break; }
        }
        if (end <= at || end <= start || end - start > 12 * 1024 * 1024) return false;
        const std::uint64_t length = end - start, skip = at - start;
        const int n = static_cast<int>(std::min<std::uint64_t>(limit - done, length - skip));
        const bool tail = end == node.size;
        if (tail && (advise & 0x20)) {
            const std::uint64_t base = u32(header) |
                (node.layout == 1 ? current.physical << 32 : 0);
            if (base > std::numeric_limits<std::uint64_t>::max() - skip ||
                !fragmentRead(base + skip, dst + done, n)) return false;
        } else {
            const bool inlineTail = tail && (advise & 8);
            std::uint64_t physical = current.physical * (std::uint64_t(1) << blockBits_);
            unsigned blocks = 1;
            const bool big = current.type == 1 ? (advise & 2) != 0 : (advise & 4) != 0;
            if (big && head + 1 < total) {
                Index following;
                if (!indexAt(head + 1, &following)) return false;
                if (following.type == 2 && following.blocks) blocks = following.blocks;
            }
            std::uint64_t packedSize = std::uint64_t(blocks) << blockBits_;
            if (inlineTail) {
                Index last;
                if (!indexAt(total - 1, &last)) return false;
                physical = last.next;
                packedSize = u16(header + 2);
            }
            if (!packedSize || packedSize > 1024 * 1024) return false;
            std::vector<std::uint8_t> input(static_cast<std::size_t>(packedSize));
            if (!(inlineTail ? readMetadata(node.metabox, physical, input.data(), static_cast<int>(packedSize))
                             : readData(0, physical, input.data(), static_cast<int>(packedSize)))) return false;
            std::vector<std::uint8_t> decoded;
            if (current.type == 0) {
                if (length > input.size()) return false;
                const std::uint64_t block = std::uint64_t(1) << blockBits_;
                if ((advise & 0x10) && !(physical % block) && !(input.size() % block)) {
                    if (input.size() > block) return false;
                    const std::size_t rotate = static_cast<std::size_t>(start % block);
                    if (rotate + length > input.size()) {
                        decoded.insert(decoded.end(), input.begin() + rotate, input.end());
                        decoded.insert(decoded.end(), input.begin(), input.begin() + (length - (input.size() - rotate)));
                    } else decoded.assign(input.begin() + rotate, input.begin() + rotate + length);
                } else decoded.assign(input.begin(), input.begin() + length);
            } else {
                const unsigned algorithm = current.type == 3 ? header[6] >> 4 : header[6] & 15;
                if (!decodeCluster(algorithm, (features_ & 1) != 0, current.partial, std::move(input), static_cast<std::size_t>(length), &decoded))
                    return false;
            }
            std::copy_n(decoded.data() + skip, n, dst + done);
        }
        done += n;
    }
    return true;
}

bool ErofsReader::readExtents(const Inode& node, std::uint64_t headerPos, const std::uint8_t* header,
                              std::uint64_t offset, std::uint8_t* dst, int count, unsigned depth) const {
    const unsigned advise = u16(header + 4);
    const unsigned record = 4u << ((advise >> 1) & 3);
    const unsigned bits = blockBits_ + (record <= 8 ? (header[7] & 15) : 0);
    if (bits > 20) return false;
    const std::uint64_t cluster = std::uint64_t(1) << bits;
    const std::uint64_t base = alignTo(headerPos + 8, record);
    const std::uint64_t records = record <= 8 ? (node.size + cluster - 1) / cluster :
        (u32(header) | (std::uint64_t(u16(header + 6)) << 32));
    if (!records || records > std::uint64_t(image_->capacity()) / record) return false;
    const std::uint64_t first = base + (record == 4 ? 8 : 0);
    std::uint64_t contiguous = 0;
    if (record == 4) {
        std::uint8_t p[8];
        if (!readMetadata(node.metabox, base, p, 8)) return false;
        contiguous = u64(p);
    }
    const auto get = [&](std::uint64_t i, std::uint8_t* p) {
        return i < records && readMetadata(node.metabox, first + i * record, p, record);
    };
    const auto logical = [&](const std::uint8_t* p) -> std::uint64_t {
        return u32(p + 12) | (record > 16 ? std::uint64_t(u32(p + 16)) << 32 : 0);
    };
    const std::uint64_t limit = std::min<std::uint64_t>(count, node.size - offset);
    std::uint64_t done = 0;
    while (done < limit) {
        const std::uint64_t at = offset + done;
        std::uint64_t i = 0, start = 0, end = node.size, physical = 0;
        std::uint8_t entry[32] = {};
        if (record <= 8) {
            i = at / cluster;
            start = i * cluster;
            end = std::min(node.size, start + cluster);
            if (record == 4) {
                physical = contiguous;
                for (std::uint64_t j = 0; j < i; ++j) {
                    if (!get(j, entry)) return false;
                    physical += u32(entry) & 0x1fffffu;
                }
            }
            if (!get(i, entry)) return false;
            if (record == 8) physical = u32(entry + 4);
        } else {
            std::uint64_t lo = 0, hi = records;
            while (lo < hi) {
                const std::uint64_t mid = lo + (hi - lo) / 2;
                if (!get(mid, entry)) return false;
                if (logical(entry) <= at) lo = mid + 1; else hi = mid;
            }
            if (!lo) return false;
            i = lo - 1;
            if (!get(i, entry)) return false;
            start = logical(entry);
            physical = u32(entry + 4) | (std::uint64_t(u32(entry + 8)) << 32);
            if (i + 1 < records) {
                std::uint8_t next[32];
                if (!get(i + 1, next)) return false;
                end = std::min(node.size, logical(next));
            }
        }
        if (start > at || end <= at || end - start > 12 * 1024 * 1024) return false;
        const std::uint32_t encoded = u32(entry), size = encoded & 0x1fffffu;
        const std::uint64_t skip = at - start, length = end - start;
        const int n = static_cast<int>(std::min(limit - done, end - at));
        if ((advise & 0x20) && i + 1 == records) {
            const std::uint64_t fragment = record > 4 ? physical << 32 : 0;
            const std::uint64_t pos = fragment | encoded;
            Inode packed;
            if (!packed_ || packed_ == node.nid || depth >= 2 || !inode(packed_, &packed) ||
                pos > packed.size || skip > packed.size - pos ||
                std::uint64_t(n) > packed.size - pos - skip ||
                readNode(packed, pos + skip, dst + done, n, depth + 1) != n) return false;
        } else if (!size) {
            std::fill_n(dst + done, n, std::uint8_t(0));
        } else if (!(encoded >> 28)) {
            if (skip + n > size) return false;
            const std::uint64_t block = std::uint64_t(1) << blockBits_;
            if ((advise & 0x10) && !(physical % block) && !(size % block)) {
                if (size > block) return false;
                const std::uint64_t shift = (start + skip) % block;
                const int firstPart = static_cast<int>(std::min<std::uint64_t>(block - shift, n));
                if (!readData(0, physical + shift, dst + done, firstPart) ||
                    (n > firstPart && !readData(0, physical, dst + done + firstPart, n - firstPart))) return false;
            } else if (!readData(0, physical + skip, dst + done, n)) return false;
        } else {
            if (size > 1024 * 1024) return false;
            std::vector<std::uint8_t> input(size), decoded;
            if (!readData(0, physical, input.data(), size) ||
                !decodeCluster((encoded >> 28) - 1, (features_ & 1) != 0, (encoded & (1u << 27)) != 0, std::move(input),
                               static_cast<std::size_t>(length), &decoded)) return false;
            std::copy_n(decoded.data() + skip, n, dst + done);
        }
        done += n;
    }
    return true;
}

}  // namespace fs
}  // namespace peare

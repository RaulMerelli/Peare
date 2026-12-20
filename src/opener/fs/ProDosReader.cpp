#include "ProDosReader.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <set>

namespace peare {
namespace fs {
namespace {

unsigned word(const std::uint8_t* p) {
    return unsigned(p[0]) | (unsigned(p[1]) << 8);
}

unsigned length24(const std::uint8_t* p) {
    return word(p) | (unsigned(p[2]) << 16);
}

bool validName(const std::uint8_t* p, unsigned n) {
    if (!n || n > 15 || p[0] < 'A' || p[0] > 'Z') return false;
    for (unsigned i = 1; i < n; ++i)
        if (!(p[i] >= 'A' && p[i] <= 'Z') && !(p[i] >= '0' && p[i] <= '9') && p[i] != '.')
            return false;
    return true;
}

bool volumeHeader(const std::uint8_t* b, unsigned* blocks) {
    const std::uint8_t* h = b + 4;
    if ((h[0] >> 4) != 15 || !validName(h + 1, h[0] & 15) ||
        h[31] != 39 || h[32] != 13 || word(b) != 0) return false;
    const unsigned total = word(h + 37), bitmap = word(h + 35), next = word(b + 2);
    if (total < 7 || bitmap < 3 || bitmap >= total || (next && (next < 3 || next >= total)))
        return false;
    *blocks = total;
    return true;
}

// ProDOS sector numbers and DOS 3.3 file order differ on 16-sector floppies.
const unsigned dosSectors[16] = {0, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 15};

std::int64_t sectorOffset(unsigned block, unsigned half, bool dos) {
    if (!dos) return std::int64_t(block) * 512 + half * 256;
    const unsigned sector = (block % 8) * 2 + half;
    return (std::int64_t(block / 8) * 16 + dosSectors[sector]) * 256;
}

bool sameName(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::toupper(static_cast<unsigned char>(a[i])) !=
            std::toupper(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

std::string entryName(const std::uint8_t* r) {
    const unsigned n = r[0] & 15;
    if (!validName(r + 1, n)) return {};
    std::string name(reinterpret_cast<const char*>(r + 1), n);
    const unsigned flags = word(r + 28);
    if (flags & 0x8000)
        for (unsigned i = 0; i < n; ++i)
            if ((flags & (0x4000 >> i)) && name[i] >= 'A' && name[i] <= 'Z')
                name[i] = char(name[i] - 'A' + 'a');
    return name;
}

class ProDosFileStore final : public IByteStore {
public:
    ProDosFileStore(std::int64_t size, std::function<int(std::int64_t, std::uint8_t*, int)> read)
        : size_(size), read_(std::move(read)) {}
    std::int64_t capacity() const override { return size_; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (pos < 0 || pos >= size_ || !dst || count <= 0) return 0;
        return read_(pos, dst, static_cast<int>(std::min<std::int64_t>(count, size_ - pos)));
    }
private:
    std::int64_t size_;
    std::function<int(std::int64_t, std::uint8_t*, int)> read_;
};

}  // namespace

bool ProDosReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    unsigned blocks = 0;
    return data && ((size >= 1067 && volumeHeader(data + 1024, &blocks)) ||
                    (size >= 2859 && volumeHeader(data + 2816, &blocks)));
}

bool ProDosReader::hasHeader(const ByteStorePtr& image) {
    if (!image || image->capacity() < 7 * 512) return false;
    std::uint8_t header[43];
    unsigned blocks = 0;
    for (unsigned order = 0; order < 2; ++order) {
        if (order && image->capacity() != 143360 && image->capacity() != 163840) continue;
        if (image->readExactlyChecked(sectorOffset(2, 0, order != 0), header, sizeof(header)) &&
            volumeHeader(header, &blocks) && std::int64_t(blocks) * 512 <= image->capacity())
            return true;
    }
    return false;
}

ProDosReader::ProDosReader(ByteStorePtr image) : image_(std::move(image)) {
    std::uint8_t header[43];
    for (unsigned order = 0; image_ && order < 2; ++order) {
        if (order && image_->capacity() != 143360 && image_->capacity() != 163840) continue;
        unsigned blocks = 0;
        if (!image_->readExactlyChecked(sectorOffset(2, 0, order != 0), header, sizeof(header)) ||
            !volumeHeader(header, &blocks) || std::int64_t(blocks) * 512 > image_->capacity())
            continue;
        blocks_ = blocks;
        dosOrder_ = order != 0;
        std::vector<Node> root;
        if (!directory(2, true, &root)) continue;
        valid_ = true;
        return;
    }
    error_ = "Invalid ProDOS volume directory";
}

std::string ProDosReader::friendlyName() const {
    return dosOrder_ ? "ProDOS (DOS sector order)" : "ProDOS";
}

bool ProDosReader::readBytes(std::uint32_t block, unsigned offset, std::uint8_t* dst, int count) const {
    if (!image_ || block >= blocks_ || offset > 512 || count < 0 ||
        unsigned(count) > 512 - offset) return false;
    while (count) {
        const unsigned half = offset / 256, within = offset % 256;
        const int n = std::min(count, int(256 - within));
        if (!image_->readExactlyChecked(sectorOffset(block, half, dosOrder_) + within, dst, n))
            return false;
        offset += unsigned(n);
        dst += n;
        count -= n;
    }
    return true;
}

bool ProDosReader::directory(unsigned key, bool root, std::vector<Node>* out) const {
    if (!key || key >= blocks_) return false;
    std::set<unsigned> seen;
    unsigned block = key, previous = 0;
    bool first = true;
    while (block) {
        std::uint8_t data[512];
        if (!seen.insert(block).second || !readBytes(block, 0, data, sizeof(data)) ||
            word(data) != previous) return false;
        if (first) {
            const std::uint8_t* h = data + 4;
            if ((h[0] >> 4) != (root ? 15 : 14) || !validName(h + 1, h[0] & 15) ||
                h[31] != 39 || h[32] != 13) return false;
        }
        for (unsigned i = first ? 1 : 0; i < 13; ++i) {
            const std::uint8_t* r = data + 4 + i * 39;
            const unsigned kind = r[0] >> 4;
            if (!kind) continue;
            Node node;
            node.name = entryName(r);
            node.kind = kind;
            node.key = word(r + 17);
            node.blocks = word(r + 19);
            node.length = length24(r + 21);
            if (node.name.empty()) return false;
            out->push_back(node);
        }
        previous = block;
        block = word(data + 2);
        first = false;
    }
    return true;
}

bool ProDosReader::forks(const Node& node, std::vector<Node>* out) const {
    std::uint8_t data[512];
    if (node.kind != 5 || !node.key || !readBytes(node.key, 0, data, sizeof(data))) return false;
    for (unsigned i = 0; i < 2; ++i) {
        const std::uint8_t* p = data + i * 256;
        Node fork;
        fork.name = i ? "Resource Fork" : "Data Fork";
        fork.kind = p[0];
        fork.key = word(p + 1);
        fork.blocks = word(p + 3);
        fork.length = length24(p + 5);
        if (!fork.kind && !fork.length) continue;
        if (fork.kind < 1 || fork.kind > 3) return false;
        out->push_back(fork);
    }
    return true;
}

bool ProDosReader::resolve(const std::string& path, Node* out) const {
    Node current;
    current.kind = 13;
    current.key = 2;
    std::size_t start = 0;
    while (start < path.size()) {
        const std::size_t end = path.find('/', start);
        const std::string part = path.substr(start, end == std::string::npos ? end : end - start);
        std::vector<Node> children;
        if (part.empty() || (current.kind == 13 ? !directory(current.key, current.key == 2, &children)
                             : current.kind == 5 ? !forks(current, &children) : true)) return false;
        const auto it = std::find_if(children.begin(), children.end(),
            [&part](const Node& n) { return sameName(n.name, part); });
        if (it == children.end()) return false;
        current = *it;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    *out = current;
    return true;
}

std::vector<DiscEntry> ProDosReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    Node node;
    std::vector<Node> children;
    if (!valid_ || !resolve(path, &node)) return result;
    const bool ok = node.kind == 13 ? directory(node.key, node.key == 2, &children)
                                   : node.kind == 5 && forks(node, &children);
    if (!ok) return result;
    for (const Node& child : children) {
        const bool dir = child.kind == 13 || child.kind == 5;
        DiscEntry entry(child.name, dir, dir ? 0 : child.length);
        if (!dir && child.kind == 4) {
            entry.type = "PRODOS_PASCAL_AREA";
        } else if (!dir && (child.kind < 1 || child.kind > 3)) {
            entry.type = "PRODOS_UNSUPPORTED_STORAGE";
        }
        result.push_back(entry);
    }
    return result;
}

int ProDosReader::readNode(const Node& node, std::int64_t pos, std::uint8_t* dst, int count) const {
    if (pos < 0 || !dst || count <= 0) return 0;
    const std::int64_t size = node.length;
    if (pos >= size) return 0;
    count = static_cast<int>(std::min<std::int64_t>(count, size - pos));
    int done = 0;
    while (done < count) {
        const std::uint64_t at = std::uint64_t(pos + done);
        const unsigned index = unsigned(at / 512), offset = unsigned(at % 512);
        const int n = std::min(count - done, int(512 - offset));
        unsigned block = node.key;
        std::uint8_t pointers[512];
        if (node.kind == 2 || node.kind == 3) {
            if ((node.kind == 2 && index >= 256) || (node.kind == 3 && index >= 32768))
                break;
            if (node.kind == 3) {
                if (!block || !readBytes(block, 0, pointers, sizeof(pointers))) break;
                const unsigned group = index / 256;
                block = unsigned(pointers[group]) | (unsigned(pointers[group + 256]) << 8);
            }
            if (block) {
                if (!readBytes(block, 0, pointers, sizeof(pointers))) break;
                const unsigned slot = index % 256;
                block = unsigned(pointers[slot]) | (unsigned(pointers[slot + 256]) << 8);
            }
        } else if (node.kind != 1 || index) {
            break;
        }
        if (!block) std::fill(dst + done, dst + done + n, std::uint8_t(0));
        else if (!readBytes(block, offset, dst + done, n)) break;
        done += n;
    }
    return done;
}

ByteStorePtr ProDosReader::openFile(const std::string& path) const {
    Node node;
    if (!valid_ || !resolve(path, &node) || node.kind < 1 || node.kind > 3) return {};
    const ProDosReader reader(*this);
    const std::int64_t size = node.length;
    return std::make_shared<ProDosFileStore>(size,
        [reader, node](std::int64_t pos, std::uint8_t* dst, int count) {
            return reader.readNode(node, pos, dst, count);
        });
}

}  // namespace fs
}  // namespace peare

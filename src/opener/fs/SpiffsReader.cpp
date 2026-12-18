#include "SpiffsReader.h"

#include <algorithm>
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

bool live(std::uint8_t flags, bool index) {
    return (flags & 0x87) == (index ? 0x80 : 0x84) && (!index || (flags & 0x40));
}

class SpiffsFileStore final : public IByteStore {
public:
    SpiffsFileStore(ByteStorePtr image, std::uint32_t page, std::uint32_t size,
                    std::uint16_t id, bool bigEndian,
                    std::vector<std::uint32_t> pages)
        : image_(std::move(image)), page_(page), size_(size), id_(id),
          bigEndian_(bigEndian), pages_(std::move(pages)) {}

    std::int64_t capacity() const override { return size_; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || count <= 0 || pos >= size_) return 0;
        const std::uint32_t payload = page_ - 5;
        int remaining = static_cast<int>(std::min<std::int64_t>(count, size_ - pos));
        int done = 0;
        while (remaining > 0) {
            const std::uint64_t at = std::uint64_t(pos) + done;
            const std::size_t index = static_cast<std::size_t>(at / payload);
            if (index >= pages_.size()) break;
            const std::uint32_t offset = static_cast<std::uint32_t>(at % payload);
            const int n = std::min<int>(remaining, payload - offset);
            const std::int64_t base = std::int64_t(pages_[index]) * page_;
            std::uint8_t header[5];
            if (!image_->readExactlyChecked(base, header, 5) ||
                word(header, bigEndian_) != id_ || word(header + 2, bigEndian_) != index ||
                !live(header[4], false)) break;
            const std::int64_t physical = base + 5 + offset;
            if (!image_->readExactlyChecked(physical, dst + done, n)) break;
            done += n;
            remaining -= n;
        }
        return done;
    }

private:
    ByteStorePtr image_;
    std::uint32_t page_;
    std::uint32_t size_;
    std::uint16_t id_;
    bool bigEndian_;
    std::vector<std::uint32_t> pages_;
};

}  // namespace

SpiffsReader::SpiffsReader(ByteStorePtr image) : image_(std::move(image)) {
    valid_ = parse();
    if (!valid_) error_ = "Invalid or unsupported SPIFFS geometry or page index";
}

bool SpiffsReader::detect(const ByteStorePtr& image) {
    SpiffsReader reader(image);
    return reader.valid();
}

bool SpiffsReader::findGeometry(Geometry* geometry,
                                std::map<std::string, File>* files) const {
    if (!image_ || image_->capacity() < 512 || image_->capacity() % 64) return false;
    const std::int64_t size = image_->capacity();
    if (size / 64 > 65536 && size > 4096LL * 65536) return false;
    std::vector<std::uint8_t> prefix(static_cast<std::size_t>(std::min<std::int64_t>(size, 8192)));
    if (!image_->readExactlyChecked(0, prefix.data(), static_cast<int>(prefix.size()))) return false;
    const auto read = [&](std::int64_t offset, std::uint8_t* dst, int count) {
        if (offset >= 0 && std::uint64_t(offset) + count <= prefix.size()) {
            std::copy_n(prefix.data() + offset, count, dst);
            return true;
        }
        return image_->readExactlyChecked(offset, dst, count);
    };
    for (std::uint32_t page = 64; page <= 4096; page *= 2) {
        if (size % page || size / page > 65536) continue;
        for (std::uint32_t pagesPerBlock = 4; pagesPerBlock <= 256; pagesPerBlock *= 2) {
            const std::uint32_t block = page * pagesPerBlock;
            if (size % block || size / block < 2) continue;
            const std::uint32_t lookup = std::max<std::uint32_t>(1, pagesPerBlock * 2 / page);
            std::uint8_t magicBytes[2] = {}, nextMagic[2] = {};
            std::vector<std::uint8_t> lu(lookup * page);
            if (!read(0, lu.data(), static_cast<int>(lu.size())) ||
                !read(std::int64_t(lookup) * page - 4, magicBytes, 2)) continue;
            const bool nextAvailable = read(std::int64_t(block) + lookup * page - 4, nextMagic, 2);
            for (int endian = 0; endian < 2; ++endian) {
                const bool big = endian != 0;
                const std::uint16_t base = std::uint16_t(0x0529 ^ page);
                const std::uint16_t m0 = word(magicBytes, big), m1 = word(nextMagic, big);
                const std::uint16_t blocks = static_cast<std::uint16_t>(size / block);
                const bool magic = nextAvailable && ((m0 == base && m1 == base) ||
                    (m0 == std::uint16_t(base ^ blocks) && m1 == std::uint16_t(base ^ (blocks - 1))));
                // Reject unrelated images before scanning candidate index pages.
                bool coherent = false;
                for (std::uint32_t i = 0; i < pagesPerBlock - lookup; ++i) {
                    const std::uint16_t id = word(lu.data() + i * 2, big);
                    if (id == 0 || id == 0xffff) continue;
                    std::uint8_t head[2];
                    coherent = read(std::int64_t(lookup + i) * page, head, 2) &&
                               word(head, big) == id;
                    break;
                }
                if (!coherent && !magic) continue;
                bool found = false;
                for (std::uint32_t i = 0; i < pagesPerBlock - lookup; ++i) {
                    const std::uint16_t id = word(lu.data() + i * 2, big);
                    if (!(id & 0x8000) || id == 0xffff) continue;
                    std::uint8_t head[5];
                    if (read(std::int64_t(lookup + i) * page, head, 5) &&
                        word(head, big) == id && word(head + 2, big) == 0 && live(head[4], true)) {
                        found = true;
                        break;
                    }
                }
                if (!found && !magic) continue;
                Geometry candidate;
                candidate.page = page;
                candidate.block = block;
                candidate.bigEndian = big;
                candidate.magic = magic;
                std::map<std::string, File> parsed;
                if (parseGeometry(candidate, &parsed)) {
                    *geometry = candidate;
                    files->swap(parsed);
                    return true;
                }
            }
        }
    }
    return false;
}

bool SpiffsReader::parseGeometry(const Geometry& g, std::map<std::string, File>* files) const {
    const std::uint32_t pagesPerBlock = g.block / g.page;
    const std::uint32_t lookup = std::max<std::uint32_t>(1, pagesPerBlock * 2 / g.page);
    const std::uint32_t blocks = static_cast<std::uint32_t>(image_->capacity() / g.block);
    const std::uint32_t totalPages = blocks * pagesPerBlock;
    typedef std::pair<std::uint16_t, std::uint16_t> Key;
    std::map<Key, std::uint16_t> indexed;
    std::vector<std::uint16_t> lookupIds(totalPages, 0xffff);
    std::vector<std::uint8_t> table(lookup * g.page);
    std::uint8_t header[5];
    for (std::uint32_t block = 0; block < blocks; ++block) {
        if (!image_->readExactlyChecked(std::int64_t(block) * g.block, table.data(),
                                        static_cast<int>(table.size()))) return false;
        if (g.magic) {
            const std::uint16_t magic = word(table.data() + table.size() - 4, g.bigEndian);
            const std::uint16_t base = std::uint16_t(0x0529 ^ g.page);
            if (magic != base && magic != std::uint16_t(base ^ (blocks - block))) return false;
        }
        for (std::uint32_t i = 0; i < pagesPerBlock - lookup; ++i) {
            const std::uint16_t id = word(table.data() + 2 * i, g.bigEndian);
            if (id == 0 || id == 0xffff) continue;
            const std::uint32_t page = block * pagesPerBlock + lookup + i;
            lookupIds[page] = id;
            if (!(id & 0x8000)) continue;
            if (!image_->readExactlyChecked(std::int64_t(page) * g.page, header, 5)) return false;
            if (word(header, g.bigEndian) != id) return false;
            if (!live(header[4], true)) continue;
            const std::uint16_t span = word(header + 2, g.bigEndian);
            const Key key(id & 0x7fff, span);
            if (!indexed.emplace(key, static_cast<std::uint16_t>(page)).second)
                return false;
        }
    }
    if (indexed.empty()) return false;
    struct Header {
        std::uint16_t id;
        std::uint32_t size;
        std::string name;
        std::vector<std::uint8_t> bytes;
    };
    std::vector<Header> headers;
    std::vector<std::uint8_t> bytes(g.page);
    for (const auto& item : indexed) {
        if (item.first.second != 0) continue;
        if (!image_->readExactlyChecked(std::int64_t(item.second) * g.page,
                                        bytes.data(), static_cast<int>(g.page))) return false;
        if (g.page < 15 || bytes[12] != 1) return false;
        const auto end = std::find(bytes.begin() + 13, bytes.end(), std::uint8_t(0));
        if (end == bytes.end() || end == bytes.begin() + 13) return false;
        std::string name(bytes.begin() + 13, end);
        if (!name.empty() && name[0] == '/') name.erase(0, 1);
        if (name.empty() || name.back() == '/' || name.find("//") != std::string::npos ||
            name == "." || name == ".." || name.find("/../") != std::string::npos ||
            name.find("/./") != std::string::npos || name.compare(0, 3, "../") == 0 ||
            name.compare(0, 2, "./") == 0 || (name.size() >= 3 && name.compare(name.size() - 3, 3, "/..") == 0) ||
            (name.size() >= 2 && name.compare(name.size() - 2, 2, "/.") == 0)) return false;
        Header h;
        h.id = item.first.first;
        h.size = dword(bytes.data() + 8, g.bigEndian);
        if (h.size == 0xffffffffU) h.size = 0;
        h.name = std::move(name);
        h.bytes = bytes;
        headers.push_back(std::move(h));
    }
    if (headers.empty()) return false;
    // The index starts after the configurable name and metadata fields.
    for (std::uint32_t start = 14; start + 2 <= g.page; ++start) {
        std::map<std::string, File> result;
        bool ok = true;
        std::size_t dataCount = 0;
        for (const Header& h : headers) {
            const auto end = std::find(h.bytes.begin() + 13, h.bytes.end(), std::uint8_t(0));
            if (start <= std::size_t(end - h.bytes.begin())) { ok = false; break; }
            const std::uint32_t payload = g.page - 5;
            const std::uint64_t count = (std::uint64_t(h.size) + payload - 1) / payload;
            if (count > totalPages) { ok = false; break; }
            File file;
            file.size = h.size;
            file.id = h.id;
            std::vector<std::uint8_t> index = h.bytes;
            std::uint32_t offset = start;
            std::uint16_t span = 0;
            for (std::uint32_t n = 0; n < count; ++n) {
                if (offset + 2 > g.page) {
                    const auto it = indexed.find(Key(h.id, ++span));
                    if (it == indexed.end() ||
                        !image_->readExactlyChecked(std::int64_t(it->second) * g.page,
                                                    index.data(), static_cast<int>(g.page))) {
                        ok = false; break;
                    }
                    offset = 8;
                }
                const std::uint16_t page = word(index.data() + offset, g.bigEndian);
                offset += 2;
                if (page >= totalPages || lookupIds[page] != h.id) { ok = false; break; }
                if (n == 0 || n + 1 == count) {
                    if (!image_->readExactlyChecked(std::int64_t(page) * g.page, header, 5) ||
                        word(header, g.bigEndian) != h.id || word(header + 2, g.bigEndian) != n ||
                        !live(header[4], false)) { ok = false; break; }
                }
                file.pages.push_back(page);
                ++dataCount;
            }
            if (!ok || !result.emplace(h.name, std::move(file)).second) { ok = false; break; }
        }
        if (ok && (dataCount || g.magic)) {
            files->swap(result);
            return true;
        }
    }
    return false;
}

bool SpiffsReader::parse() {
    Geometry geometry;
    if (!findGeometry(&geometry, &files_)) return false;
    pageSize_ = geometry.page;
    bigEndian_ = geometry.bigEndian;
    return true;
}

std::vector<DiscEntry> SpiffsReader::list(const std::string& path) const {
    std::string prefix = path;
    while (!prefix.empty() && prefix[0] == '/') prefix.erase(0, 1);
    while (!prefix.empty() && prefix.back() == '/') prefix.pop_back();
    if (!prefix.empty()) prefix += '/';
    std::map<std::string, DiscEntry> children;
    for (const auto& item : files_) {
        if (item.first.compare(0, prefix.size(), prefix) != 0) continue;
        const std::string rest = item.first.substr(prefix.size());
        const std::size_t slash = rest.find('/');
        const std::string name = rest.substr(0, slash);
        if (name.empty()) continue;
        const bool directory = slash != std::string::npos;
        children[name] = DiscEntry(name, directory, directory ? 0 : item.second.size);
    }
    std::vector<DiscEntry> result;
    for (const auto& child : children) result.push_back(child.second);
    return result;
}

ByteStorePtr SpiffsReader::openFile(const std::string& path) const {
    const std::string name = !path.empty() && path[0] == '/' ? path.substr(1) : path;
    const auto it = files_.find(name);
    if (it == files_.end()) return {};
    // The byte order and object ID are needed to validate data pages as they are read.
    return std::make_shared<SpiffsFileStore>(image_, pageSize_, it->second.size,
        it->second.id, bigEndian_, it->second.pages);
}

}  // namespace fs
}  // namespace peare

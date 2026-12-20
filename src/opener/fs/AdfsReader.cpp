#include "AdfsReader.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>

namespace peare {
namespace fs {
namespace {

std::uint32_t le(const std::uint8_t* p, unsigned n) {
    std::uint32_t v = 0;
    for (unsigned i = 0; i < n; ++i) v |= std::uint32_t(p[i]) << (8 * i);
    return v;
}

unsigned oldCheck(const std::uint8_t* p) {
    unsigned sum = 0, carry = 0;
    for (int i = 254; i >= 0; --i) {
        sum += p[i] + carry;
        carry = sum >> 8;
        sum &= 255;
    }
    return sum;
}

unsigned zoneCheck(const std::uint8_t* p, unsigned size) {
    std::uint32_t a = 0, b = 0, c = 0, d = 0;
    for (unsigned i = size - 4; i != 0; i -= 4) {
        a = (a + p[i] + (d >> 8)) & 0xFFFFFFFFu; d &= 255;
        b = (b + p[i + 1] + (a >> 8)) & 0xFFFFFFFFu; a &= 255;
        c = (c + p[i + 2] + (b >> 8)) & 0xFFFFFFFFu; b &= 255;
        d = (d + p[i + 3] + (c >> 8)) & 0xFFFFFFFFu; c &= 255;
    }
    a += d >> 8;
    b = (b + p[1] + (a >> 8)) & 0xFFFFFFFFu;
    c = (c + p[2] + (b >> 8)) & 0xFFFFFFFFu;
    d += p[3] + (c >> 8);
    return (a ^ b ^ c ^ d) & 255;
}

std::uint32_t rotate(std::uint32_t v) { return (v >> 13) | (v << 19); }

unsigned dirCheck(const std::vector<std::uint8_t>& d, std::size_t end,
                  std::size_t tail, bool big) {
    std::uint32_t v = 0;
    std::size_t i = 0;
    for (; i + 3 < end; i += 4) v = le(&d[i], 4) ^ rotate(v);
    for (; i < end; ++i) v = d[i] ^ rotate(v);
    i = tail + (big ? 0 : 1);
    for (; i + 3 < d.size() - 4; i += 4) v = le(&d[i], 4) ^ rotate(v);
    if (big) for (; i < d.size() - 1; ++i) v = d[i] ^ rotate(v);
    return (v ^ (v >> 8) ^ (v >> 16) ^ (v >> 24)) & 255;
}

std::string leafName(const std::uint8_t* p, std::size_t n, bool old) {
    static const char hex[] = "0123456789ABCDEF";
    std::string s;
    for (std::size_t i = 0; i < n; ++i) {
        unsigned c = old ? (p[i] & 127) : p[i];
        if (c == 0 || c == 13) break;
        if (c < 32 || c >= 127 || c == '/' || c == '\\' || c == '%') {
            s += '%'; s += hex[c >> 4]; s += hex[c & 15];
        } else s += static_cast<char>(c);
    }
    return s;
}

bool equalName(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

bool signature(const std::uint8_t* p) {
    return std::memcmp(p, "Hugo", 4) == 0 || std::memcmp(p, "Nick", 4) == 0;
}

}  // namespace

AdfsReader::AdfsReader(ByteStorePtr image) : image_(std::move(image)) {
    if (!image_) { error_ = "Missing ADFS image"; return; }
    const std::int64_t bases[] = {0, 512};
    const std::int64_t records[] = {4, 0xDC0};
    for (std::int64_t base : bases) {
        for (std::int64_t record : records) {
            if (initNew(base, record)) {
                std::vector<Entry> root;
                if (readDirectory(root_, &root)) { valid_ = true; return; }
            }
            fragments_.clear();
        }
    }
    if (initOld()) { valid_ = true; return; }
    error_ = "Invalid ADFS map or root directory";
}

bool AdfsReader::hasHeader(const ByteStorePtr& image) {
    if (!image || image->capacity() < 163840) return false;
    return AdfsReader(image).valid();
}

bool AdfsReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    if (!data) return false;
    if (size >= 512 && oldCheck(data) == data[255] && oldCheck(data + 256) == data[511]) {
        const std::uint64_t bytes = std::uint64_t(le(data + 252, 3)) * 256;
        if (bytes >= 163840 && size >= 0x700 && signature(data + 0x201) &&
            std::memcmp(data + 0x201, data + 0x6FB, 4) == 0) return true;
        if (bytes >= 819200 && size >= 0xC00 && signature(data + 0x401) &&
            std::memcmp(data + 0x401, data + 0xBFB, 4) == 0) return true;
    }
    const std::size_t offsets[] = {4, 0xDC0};
    for (std::size_t off : offsets) {
        if (off + 60 > size) continue;
        const std::uint8_t* r = data + off;
        const unsigned log = r[0], ids = r[4], zones = r[9];
        if (log < 8 || log > 12 || ids < log + 3 || ids >= 22 || !zones ||
            ((off == 4) != (zones == 1))) continue;
        const unsigned sector = 1u << log;
        if (zones == 1) {
            if (size < sector || zoneCheck(data, sector) != data[0]) continue;
            const std::size_t root = 2 * sector;
            if (root + 8 > size) continue;
            if (r[44] ? std::memcmp(data + root + 4, "SBPr", 4) == 0
                      : signature(data + root + 1)) return true;
        } else {
            const unsigned shift = r[5];
            const unsigned spare = le(r + 10, 2);
            if (shift < 6 || shift > 30 || spare >= 8 * sector) continue;
            const std::uint64_t zoneBits = 8 * sector - spare;
            const std::uint64_t map = ((zones / 2) * zoneBits - (zones > 2 ? 480 : 0)) << shift;
            const std::uint64_t base = std::uint64_t(r[8] & 0x3F) * sector;
            if (base + map + std::uint64_t(zones) * sector > size) continue;
            const std::uint8_t* full = data + base + map + 4;
            if (full[0] == r[0] && full[4] == r[4] && full[9] == r[9] &&
                le(full + 12, 4) == le(r + 12, 4)) return true;
        }
    }
    return false;
}

std::string AdfsReader::friendlyName() const { return label_.empty() ? "Acorn ADFS" : label_; }

bool AdfsReader::initNew(std::int64_t base, std::int64_t record) {
    std::uint8_t r[60];
    if (!image_->readExactlyChecked(base + record, r, sizeof(r))) return false;
    const unsigned logSector = r[0], bits = r[4], shift = r[5], zones = r[9];
    if (logSector < 8 || logSector > 12 || bits < logSector + 3 || bits >= 22 ||
        shift < 6 || shift > 30 || !zones || (record == 4) != (zones == 1)) return false;
    const unsigned sector = 1u << logSector, spare = le(r + 10, 2);
    const std::uint64_t effectiveBase = std::uint64_t(base) +
        (zones > 1 ? std::uint64_t(r[8] & 0x3F) * sector : 0);
    const std::uint64_t size = le(r + 16, 4) | (std::uint64_t(le(r + 36, 4)) << 32);
    if (spare >= 8 * sector || !size || effectiveBase > std::uint64_t(image_->capacity()) ||
        size > std::uint64_t(image_->capacity()) - effectiveBase ||
        size > std::uint64_t(std::numeric_limits<std::int64_t>::max())) return false;
    if (zones == 1 && size / (std::uint64_t(1) << shift) > std::uint64_t(sector) * 8 - 512)
        return false;
    const std::uint64_t zoneBits = 8 * sector - spare;
    const std::uint64_t startBits = zones > 2 ? 480 : 0;
    const std::uint64_t boot = zones == 1 ? 0 : ((zones / 2) * zoneBits - startBits) << shift;
    const std::uint64_t mapSize = std::uint64_t(zones) * sector;
    if (boot > size || mapSize * 2 > size - boot || mapSize > 16 * 1024 * 1024) return false;
    std::vector<std::uint8_t> map(static_cast<std::size_t>(mapSize));
    if (!image_->readExactlyChecked(static_cast<std::int64_t>(effectiveBase + boot), map.data(),
                                     static_cast<int>(map.size()))) return false;
    if (zones > 1) {
        std::uint8_t full[60];
        std::memcpy(full, map.data() + 4, sizeof(full));
        if (full[0] != r[0] || full[4] != r[4] || full[9] != r[9] ||
            le(full + 12, 4) != le(r + 12, 4) || le(full + 16, 4) != le(r + 16, 4)) return false;
        std::memcpy(r, full, sizeof(r));
    }
    for (unsigned z = 0; z < zones; ++z)
        if (zoneCheck(map.data() + z * sector, sector) != map[z * sector]) return false;
    base_ = effectiveBase; discSize_ = size; bootMap_ = boot;
    sector_ = sector; idBits_ = bits; mapShift_ = shift; zones_ = zones; spare_ = spare;
    root_ = le(r + 12, 4); big_ = le(r + 44, 4) != 0;
    directorySize_ = big_ ? le(r + 48, 4) : 2048;
    if (!directorySize_ || directorySize_ > 16 * 1024 * 1024) return false;
    newMap_ = true; interleaved_ = false;
    label_ = big_ ? "Acorn ADFS (Big directories)" : "Acorn ADFS (new map)";
    return indexMap(map, zones, sector);
}

bool AdfsReader::indexMap(const std::vector<std::uint8_t>& map, unsigned zones, unsigned sector) {
    const std::uint64_t zoneBits = std::uint64_t(sector) * 8 - spare_;
    const std::uint64_t unit = std::uint64_t(1) << mapShift_;
    const auto bit = [&map](std::uint64_t p) -> unsigned {
        return (map[static_cast<std::size_t>(p / 8)] >> (p % 8)) & 1;
    };
    const auto bits = [&bit](std::uint64_t p, unsigned n) -> std::uint32_t {
        std::uint32_t v = 0;
        for (unsigned i = 0; i < n; ++i) v |= std::uint32_t(bit(p + i)) << i;
        return v;
    };
    for (unsigned z = 0; z < zones; ++z) {
        const std::uint64_t zoneStart = std::uint64_t(z) * sector * 8;
        const std::uint64_t start = zoneStart + (z ? 32 : 512);
        const std::uint64_t end = zones == 1
            ? start + discSize_ / unit
            : start + zoneBits - ((z == 0 && zones > 2) ? 480 : 0);
        if (end > zoneStart + std::uint64_t(sector) * 8) return false;
        std::vector<std::uint64_t> free;
        unsigned link = bits(zoneStart + 8, 15);
        std::uint64_t ptr = zoneStart + 8;
        while (link) {
            ptr += link;
            if (ptr < start || ptr + idBits_ > end || free.size() > sector * 8) return false;
            free.push_back(ptr);
            link = bits(ptr, idBits_);
        }
        std::sort(free.begin(), free.end());
        for (std::uint64_t p = start; p < end;) {
            if (end - p < idBits_) return false;
            const std::uint32_t id = bits(p, idBits_);
            std::uint64_t stop = p + idBits_;
            while (stop < end && !bit(stop)) ++stop;
            if (stop == end) return false;
            const bool isFree = std::binary_search(free.begin(), free.end(), p);
            if (!isFree && id) {
                if (fragments_.size() > 1000000) return false;
                const std::uint64_t off = p - 512 - std::uint64_t(z) * spare_;
                const std::uint64_t address = (off * unit) % discSize_;
                const std::uint64_t length = (stop - p + 1) * unit;
                fragments_[id].push_back(Fragment{address, length, z});
            }
            p = stop + 1;
        }
    }
    const std::uint64_t idsPerZone = zoneBits / (idBits_ + 1);
    for (auto& pair : fragments_) {
        const unsigned home = static_cast<unsigned>((pair.first / idsPerZone) % zones_);
        std::stable_sort(pair.second.begin(), pair.second.end(), [home, zones](const Fragment& a, const Fragment& b) {
            return (a.zone + zones - home) % zones < (b.zone + zones - home) % zones;
        });
    }
    return true;
}

bool AdfsReader::initOld() {
    std::uint8_t map[512];
    if (!image_->readExactlyChecked(0, map, sizeof(map)) || oldCheck(map) != map[255] ||
        oldCheck(map + 256) != map[511] || map[510] % 3 || map[510] > 246) return false;
    const std::uint64_t size = std::uint64_t(le(map + 252, 3)) * 256;
    if (size < 163840 || size > std::uint64_t(image_->capacity())) return false;
    newMap_ = big_ = interleaved_ = false; base_ = 0; discSize_ = size;
    sector_ = 256; directorySize_ = 1280; root_ = 2;
    std::vector<Entry> entries;
    if (size >= 819200) {
        directorySize_ = 2048; root_ = 4;
        if (!readDirectory(root_, &entries)) { directorySize_ = 1280; root_ = 2;
            if (!readDirectory(root_, &entries)) return false; }
    } else if (!readDirectory(root_, &entries)) return false;
    if (size == 655360) {
        // The layout is not recorded in the old map. Compare immediate subdirectories.
        unsigned linear = 0, striped = 0;
        for (const Entry& e : entries) if (e.directory) {
            std::vector<Entry> child;
            if (readDirectory(e.address, &child)) ++linear;
            interleaved_ = true;
            if (readDirectory(e.address, &child)) ++striped;
            interleaved_ = false;
        }
        interleaved_ = striped > linear;
    }
    label_ = directorySize_ == 2048 ? "Acorn ADFS D" : "Acorn ADFS (old map)";
    return true;
}

ByteStorePtr AdfsReader::object(std::uint32_t address, std::uint64_t length) const {
    if (!image_ || length > std::uint64_t(image_->capacity())) return ByteStorePtr();
    std::vector<ByteStorePtr> parts;
    if (!newMap_) {
        std::uint64_t pos = std::uint64_t(address) * 256;
        if (pos > discSize_ || length > discSize_ - pos) return ByteStorePtr();
        while (length) {
            std::uint64_t physical = pos;
            std::uint64_t available = discSize_ - pos;
            if (interleaved_) {
                const std::uint64_t sector = pos / 256;
                const std::uint64_t inSector = pos % 256;
                const std::uint64_t side = sector / 1280;
                const std::uint64_t within = sector % 1280;
                physical = (within / 16 * 32 + side * 16 + within % 16) * 256 + inSector;
                available = (16 - within % 16) * 256 - inSector;
            }
            const std::uint64_t take = std::min(length, available);
            if (physical + take > std::uint64_t(image_->capacity())) return ByteStorePtr();
            parts.push_back(std::make_shared<SubStore>(image_, static_cast<std::int64_t>(physical),
                                                       static_cast<std::int64_t>(take)));
            pos += take; length -= take;
        }
        return std::make_shared<ConcatStore>(std::move(parts));
    }

    const std::uint64_t rootPhysical = bootMap_ + std::uint64_t(zones_) * sector_ * 2;
    if (address == root_ && (address >> 8) == 2) {
        const std::uint64_t pos = (base_ + rootPhysical) % discSize_;
        if (pos + length > std::uint64_t(image_->capacity())) return ByteStorePtr();
        return std::make_shared<SubStore>(image_, static_cast<std::int64_t>(pos),
                                          static_cast<std::int64_t>(length));
    }
    const unsigned id = address >> 8;
    const unsigned low = address & 255;
    auto it = fragments_.find(id);
    if (it == fragments_.end()) return ByteStorePtr();
    std::uint64_t skip = low ? std::uint64_t(low - 1) * sector_ : 0;
    for (const Fragment& f : it->second) {
        if (skip >= f.length) { skip -= f.length; continue; }
        std::uint64_t pos = f.offset + skip;
        std::uint64_t take = std::min(length, f.length - skip);
        while (take) {
            const std::uint64_t physical = (pos + base_) % discSize_;
            const std::uint64_t chunk = std::min(take, discSize_ - physical);
            if (physical + chunk > std::uint64_t(image_->capacity())) return ByteStorePtr();
            parts.push_back(std::make_shared<SubStore>(image_, static_cast<std::int64_t>(physical),
                                                       static_cast<std::int64_t>(chunk)));
            pos += chunk; take -= chunk; length -= chunk;
        }
        skip = 0;
        if (!length) break;
    }
    if (length) return ByteStorePtr();
    return std::make_shared<ConcatStore>(std::move(parts));
}

bool AdfsReader::readDirectory(std::uint32_t address, std::vector<Entry>* entries) const {
    if (!entries) return false;
    const std::uint64_t initialSize = big_ ? 32 : directorySize_;
    ByteStorePtr head = object(address, initialSize);
    if (!head || head->capacity() < initialSize) return false;
    std::vector<std::uint8_t> d = head->readRange(0, static_cast<std::int64_t>(initialSize));
    if (d.size() != initialSize) return false;
    const bool isBig = newMap_ && big_ && std::memcmp(d.data() + 4, "SBPr", 4) == 0;
    if (big_ && !isBig) return false;
    std::uint64_t size = initialSize;
    std::uint32_t count = 0, nameLength = 0, namesSize = 0;
    std::size_t entryStart = 5, entrySize = 26, tail = 0;
    bool old = !newMap_ && directorySize_ == 1280;
    if (isBig) {
        nameLength = le(d.data() + 8, 4); size = le(d.data() + 12, 4);
        count = le(d.data() + 16, 4); namesSize = le(d.data() + 20, 4);
        if (size < 40 || size > 16 * 1024 * 1024 || count > 500000 ||
            nameLength > size - 40 || namesSize > size) return false;
        ByteStorePtr full = object(address, size);
        if (!full) return false;
        d = full->readRange(0, static_cast<std::int64_t>(size));
        if (d.size() != size || std::memcmp(d.data() + size - 8, "oven", 4) != 0 ||
            d[size - 4] != d[0]) return false;
        tail = static_cast<std::size_t>(size - 8);
        const std::uint64_t start = (28 + nameLength + 1 + 3) & ~std::uint64_t(3);
        if (start + std::uint64_t(count) * 28 + namesSize > size - 8) return false;
        entryStart = static_cast<std::size_t>(start); entrySize = 28;
        const std::size_t end = entryStart + count * entrySize + namesSize;
        if (d[size - 1] != dirCheck(d, end, tail, true)) return false;
    } else {
        const std::size_t sig = old ? 1 : 1;
        if (!signature(d.data() + sig) ||
            std::memcmp(d.data() + (old ? 0x4FB : 0x7FB), d.data() + sig, 4) != 0 ||
            d[0] != d[old ? 0x4FA : 0x7FA]) return false;
        tail = old ? 0x4CB : 0x7D7;
        if (!old && d[tail + 40] != dirCheck(d, [&d]() {
            std::size_t n = 0; while (n < 77 && d[5 + n * 26]) ++n;
            return std::size_t(5 + n * 26);
        }(), tail, false)) return false;
        for (unsigned i = 0; i < (old ? 47u : 77u); ++i) {
            const std::size_t off = 5 + i * 26;
            if (!d[off]) break;
            const std::uint32_t indirect = le(d.data() + off + 22, 3);
            const bool directory = old ? (d[off + 3] & 0x80) != 0 : (d[off + 25] & 8) != 0;
            entries->push_back(Entry{leafName(d.data() + off, 10, old), indirect,
                                     le(d.data() + off + 18, 4), directory});
        }
        return true;
    }

    for (std::uint32_t i = 0; i < count; ++i) {
        const std::size_t off = entryStart + i * entrySize;
        const std::uint32_t len = le(d.data() + off + (isBig ? 8 : 18), 4);
        const std::uint32_t indirect = le(d.data() + off + (isBig ? 12 : 22), isBig ? 4 : 3);
        const std::uint32_t atts = le(d.data() + off + (isBig ? 16 : 25), isBig ? 4 : 1);
        std::string name;
        if (isBig) {
            const std::uint32_t n = le(d.data() + off + 20, 4);
            const std::uint32_t ptr = le(d.data() + off + 24, 4);
            const std::size_t heap = entryStart + count * entrySize;
            if (ptr > namesSize || n > namesSize - ptr) return false;
            name = leafName(d.data() + heap + ptr, n, false);
        } else name = leafName(d.data() + off, 10, false);
        entries->push_back(Entry{name, indirect, len, (atts & 8) != 0});
    }
    return true;
}

bool AdfsReader::resolve(const std::string& path, Entry* result) const {
    if (!valid_ || !result) return false;
    std::vector<Entry> current;
    if (!readDirectory(root_, &current)) return false;
    std::size_t pos = 0;
    while (pos < path.size() && path[pos] == '/') ++pos;
    if (pos == path.size()) return false;
    while (pos < path.size()) {
        const std::size_t end = path.find('/', pos);
        const std::string part = path.substr(pos, end == std::string::npos ? end : end - pos);
        auto it = std::find_if(current.begin(), current.end(), [&part](const Entry& e) {
            return equalName(e.name, part);
        });
        if (it == current.end()) return false;
        if (end == std::string::npos) { *result = *it; return true; }
        if (!it->directory || !readDirectory(it->address, &current)) return false;
        pos = end + 1;
    }
    return false;
}

std::vector<DiscEntry> AdfsReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    std::vector<Entry> entries;
    if (!valid_) return result;
    if (path.empty() || path == "/") {
        if (!readDirectory(root_, &entries)) return result;
    } else {
        Entry dir;
        if (!resolve(path, &dir) || !dir.directory || !readDirectory(dir.address, &entries))
            return result;
    }
    for (const Entry& entry : entries)
        result.push_back(DiscEntry(entry.name, entry.directory, entry.length));
    return result;
}

ByteStorePtr AdfsReader::openFile(const std::string& path) const {
    Entry entry;
    if (!resolve(path, &entry) || entry.directory) return ByteStorePtr();
    return object(entry.address, entry.length);
}

}  // namespace fs
}  // namespace peare

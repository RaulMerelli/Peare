#include "CpmReader.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <set>

namespace peare {
namespace fs {
namespace {

enum class Order { Dos, ProDos, Linear };

Order extensionOrder(const std::string& name, bool* specified) {
    const std::size_t dot = name.find_last_of('.');
    std::string ext = dot == std::string::npos ? "" : name.substr(dot);
    for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
    *specified = ext == ".do" || ext == ".dsk" || ext == ".po";
    return ext == ".po" ? Order::ProDos : Order::Dos;
}

// Map CP/M logical sectors to the two common unadorned Apple II image orders.
class CpmSectors final : public IByteStore {
public:
    CpmSectors(ByteStorePtr image, Order order) : image_(std::move(image)), order_(order) {}
    std::int64_t capacity() const override { return image_->capacity(); }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        static const unsigned dos[16] = {0, 6, 12, 3, 9, 15, 14, 5, 11, 2, 8, 7, 13, 4, 10, 1};
        static const unsigned prodos[16] = {0, 9, 3, 12, 6, 15, 1, 10, 4, 13, 7, 8, 2, 11, 5, 14};
        if (!dst || pos < 0 || pos >= capacity() || count <= 0) return 0;
        count = int(std::min<std::int64_t>(count, capacity() - pos));
        if (order_ == Order::Linear) return image_->read(pos, dst, count);
        const unsigned* map = order_ == Order::Dos ? dos : prodos;
        int done = 0;
        while (done < count) {
            const std::int64_t at = pos + done;
            const unsigned sector = unsigned((at / 256) % 16);
            const int offset = int(at % 256);
            const int n = std::min(count - done, 256 - offset);
            const int got = image_->read((at / 4096 * 16 + map[sector]) * 256 + offset, dst + done, n);
            if (got <= 0) break;
            done += got;
        }
        return done;
    }
private:
    ByteStorePtr image_;
    Order order_;
};

ByteStorePtr ordered(const ByteStorePtr& image, Order order) {
    return std::make_shared<CpmSectors>(image, order);
}

std::string userName(unsigned user) {
    char text[16];
    std::snprintf(text, sizeof(text), "User %02u", user);
    return text;
}

bool fileName(const std::uint8_t* p, std::string* name) {
    std::string base, ext;
    for (unsigned i = 0; i < 11; ++i) {
        const unsigned c = p[i] & 0x7f;
        if (c == ' ') continue;
        if (c < 0x21 || c > 0x7e || std::string("<>.,;:=?*[]/\\").find(char(c)) != std::string::npos)
            return false;
        (i < 8 ? base : ext).push_back(char(std::toupper(c)));
    }
    if (base.empty()) return false;
    *name = ext.empty() ? base : base + "." + ext;
    return true;
}

class CpmFileStore final : public IByteStore {
public:
    CpmFileStore(ByteStorePtr blocks, std::map<unsigned, std::vector<unsigned>> extents,
                 std::int64_t size, bool large)
        : blocks_(std::move(blocks)), extents_(std::move(extents)), size_(size), large_(large) {}
    std::int64_t capacity() const override { return size_; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!dst || pos < 0 || pos >= size_ || count <= 0) return 0;
        count = int(std::min<std::int64_t>(count, size_ - pos));
        const unsigned unit = large_ ? 2048 : 1024;
        int done = 0;
        while (done < count) {
            const std::int64_t at = pos + done;
            const unsigned extent = unsigned(at / 16384), index = unsigned(at % 16384) / unit;
            const unsigned within = unsigned(at % unit);
            const int n = std::min(count - done, int(unit - within));
            const auto it = extents_.find(extent);
            const unsigned alloc = it == extents_.end() ? 0 : it->second[index];
            if (!alloc) std::fill(dst + done, dst + done + n, std::uint8_t(0xe5));
            else {
                unsigned block = (large_ ? 32 : 24) + alloc * (unit / 512);
                if (!large_) block %= 280;
                if (!blocks_->readExactlyChecked(std::int64_t(block) * 512 + within, dst + done, n)) break;
            }
            done += n;
        }
        return done;
    }
private:
    ByteStorePtr blocks_;
    std::map<unsigned, std::vector<unsigned>> extents_;
    std::int64_t size_;
    bool large_;
};

}  // namespace

bool CpmReader::parse(const ByteStorePtr& blocks, bool large, std::vector<File>* files) const {
    const unsigned entries = large ? 256 : 64, limit = large ? 392 : 140;
    const unsigned pointers = large ? 8 : 16, reserved = large ? 4 : 2;
    std::vector<std::uint8_t> dir(entries * 32);
    if (!blocks->readExactlyChecked(large ? 16384 : 12288, dir.data(), int(dir.size()))) return false;
    std::map<std::pair<unsigned, std::string>, std::size_t> index;
    std::set<unsigned> used;
    for (unsigned slot = 0; slot < entries; ++slot) {
        const std::uint8_t* p = dir.data() + slot * 32;
        if (p[0] == 0xe5) continue;
        if (p[0] == 31 && !large && std::string(reinterpret_cast<const char*>(p + 1), 8) == "cp/m    " &&
            std::string(reinterpret_cast<const char*>(p + 9), 3) == "sys") continue;
        if (p[0] > 15 || p[12] > 31 || p[14] > 15 || p[15] > 128 || p[13] > 128) return false;
        std::string name;
        if (!fileName(p + 1, &name)) return false;
        const auto key = std::make_pair(unsigned(p[0]), name);
        auto found = index.find(key);
        if (found == index.end()) {
            index[key] = files->size();
            File file;
            file.name = name;
            file.user = p[0];
            files->push_back(file);
            found = index.find(key);
        }
        File& file = (*files)[found->second];
        const unsigned extent = unsigned(p[14]) * 32 + p[12];
        if (file.extents.count(extent)) return false;
        std::vector<unsigned> alloc;
        for (unsigned i = 0; i < pointers; ++i) {
            const unsigned value = large ? unsigned(p[16 + i * 2]) | (unsigned(p[17 + i * 2]) << 8) : p[16 + i];
            if (value && (value < reserved || value >= limit || !used.insert(value).second)) return false;
            alloc.push_back(value);
        }
        file.extents[extent] = std::move(alloc);
        const unsigned tail = p[15] ? (unsigned(p[15]) - 1) * 128 + (p[13] ? p[13] : 128) : 0;
        file.length = std::max(file.length, std::int64_t(extent) * 16384 + tail);
    }
    return !files->empty();
}

bool CpmReader::hasHeader(const ByteStorePtr& image) {
    if (!image) return false;
    const std::int64_t size = image->capacity();
    if (size != 143360 && size != 819200) return false;
    CpmReader reader({}, "");
    std::vector<File> files;
    if (size == 819200) return reader.parse(ordered(image, Order::Linear), true, &files);
    if (reader.parse(ordered(image, Order::Dos), false, &files)) return true;
    files.clear();
    return reader.parse(ordered(image, Order::ProDos), false, &files);
}

bool CpmReader::hasImage(const std::uint8_t* data, std::size_t size) {
    return hasPrefix(data, size, std::int64_t(size));
}

bool CpmReader::hasPrefix(const std::uint8_t* data, std::size_t size, std::int64_t imageSize) {
    if (!data || (imageSize != 143360 && imageSize != 819200) ||
        size < (imageSize == 819200 ? 24576u : 14336u)) return false;
    auto store = std::make_shared<ExternalStore>(data, std::int64_t(size), std::shared_ptr<void>());
    CpmReader reader({}, "");
    std::vector<File> files;
    if (imageSize == 819200) return reader.parse(ordered(store, Order::Linear), true, &files);
    if (reader.parse(ordered(store, Order::Dos), false, &files)) return true;
    files.clear();
    return reader.parse(ordered(store, Order::ProDos), false, &files);
}

CpmReader::CpmReader(ByteStorePtr image, const std::string& name) {
    if (!image) { error_ = "Missing CP/M image"; return; }
    large_ = image->capacity() == 819200;
    if (!large_ && image->capacity() != 143360) { error_ = "Unsupported CP/M geometry"; return; }
    if (large_) {
        blocks_ = ordered(image, Order::Linear);
        valid_ = parse(blocks_, true, &files_);
    } else {
        bool specified = false;
        const Order preferred = extensionOrder(name, &specified);
        std::vector<File> dos, prodos;
        const ByteStorePtr d = ordered(image, Order::Dos), p = ordered(image, Order::ProDos);
        const bool hasDos = parse(d, false, &dos), hasProDos = parse(p, false, &prodos);
        if (hasDos && hasProDos && !specified) {
            error_ = "Ambiguous CP/M sector order; use .do or .po";
            return;
        }
        const bool useDos = hasDos && (!hasProDos || preferred == Order::Dos);
        if (useDos || hasProDos) {
            blocks_ = useDos ? d : p;
            files_ = useDos ? std::move(dos) : std::move(prodos);
            valid_ = true;
        }
    }
    if (!valid_) error_ = "Invalid Apple II CP/M directory";
}

std::string CpmReader::friendlyName() const {
    return large_ ? "Apple II CP/M 800 KiB" : "Apple II CP/M 140 KiB";
}

std::vector<DiscEntry> CpmReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    if (!valid_) return result;
    std::set<unsigned> users;
    for (const File& file : files_) {
        if (path.empty() || path == "/") {
            if (!file.user) result.push_back(DiscEntry(file.name, false, file.length));
            else if (users.insert(file.user).second) result.push_back(DiscEntry(userName(file.user), true, 0));
        } else if (file.user && path == userName(file.user)) {
            result.push_back(DiscEntry(file.name, false, file.length));
        }
    }
    return result;
}

ByteStorePtr CpmReader::openFile(const std::string& path) const {
    for (const File& file : files_) {
        const std::string full = file.user ? userName(file.user) + "/" + file.name : file.name;
        if (full == path) return std::make_shared<CpmFileStore>(blocks_, file.extents, file.length, large_);
    }
    return {};
}

}  // namespace fs
}  // namespace peare

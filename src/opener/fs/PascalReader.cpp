#include "PascalReader.h"

#include <algorithm>
#include <cctype>
#include <set>

namespace peare {
namespace fs {
namespace {

unsigned word(const std::uint8_t* p) {
    return unsigned(p[0]) | (unsigned(p[1]) << 8);
}

bool header(const std::uint8_t* p) {
    if (word(p) != 0 || word(p + 2) != 6 || word(p + 4) != 0 ||
        !p[6] || p[6] > 7 || word(p + 14) < 6 || word(p + 16) > 77) return false;
    for (unsigned i = 0; i < p[6]; ++i)
        if (p[7 + i] < 0x21 || p[7 + i] > 0x7e) return false;
    return true;
}

std::string folded(std::string name) {
    for (char& c : name) c = char(std::toupper(static_cast<unsigned char>(c)));
    return name;
}

// DOS 3.3 sector order differs from the logical order of Pascal blocks.
class DosOrderStore final : public IByteStore {
public:
    explicit DosOrderStore(ByteStorePtr image) : image_(std::move(image)) {}
    std::int64_t capacity() const override { return image_->capacity(); }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        static const unsigned sectors[16] = {0, 14, 13, 12, 11, 10, 9, 8,
                                              7, 6, 5, 4, 3, 2, 1, 15};
        if (!dst || pos < 0 || pos >= capacity() || count <= 0) return 0;
        count = int(std::min<std::int64_t>(count, capacity() - pos));
        int done = 0;
        while (done < count) {
            const std::int64_t at = pos + done;
            const unsigned sector = unsigned((at / 256) % 16);
            const int offset = int(at % 256);
            const int n = std::min(count - done, 256 - offset);
            const std::int64_t physical = (at / 4096 * 16 + sectors[sector]) * 256 + offset;
            const int got = image_->read(physical, dst + done, n);
            if (got <= 0) break;
            done += got;
        }
        return done;
    }
private:
    ByteStorePtr image_;
};

ByteStorePtr ordered(const ByteStorePtr& image, bool dos) {
    return dos ? std::make_shared<DosOrderStore>(image) : image;
}

bool dosSize(const ByteStorePtr& image) {
    return image && (image->capacity() == 143360 || image->capacity() == 163840);
}

bool readHeader(const ByteStorePtr& image, std::uint8_t* p) {
    return image && image->capacity() >= 3072 &&
        image->readExactlyChecked(1024, p, 26) && header(p) &&
        std::int64_t(word(p + 14)) * 512 <= image->capacity();
}

}  // namespace

bool PascalReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    return data && ((size >= 1050 && header(data + 1024)) ||
                    (size >= 2842 && header(data + 2816)));
}

bool PascalReader::hasHeader(const ByteStorePtr& image) {
    std::uint8_t p[26];
    return readHeader(image, p) || (dosSize(image) && readHeader(ordered(image, true), p));
}

PascalReader::PascalReader(ByteStorePtr image) {
    for (unsigned order = 0; image && order < 2; ++order) {
        if (order && !dosSize(image)) continue;
        ByteStorePtr blocks = ordered(image, order != 0);
        std::uint8_t directory[2048];
        if (!readHeader(blocks, directory) || !blocks->readExactlyChecked(1024, directory, sizeof(directory)))
            continue;
        const unsigned total = word(directory + 14), expected = word(directory + 16);
        std::vector<File> files;
        std::set<std::string> names;
        unsigned previousEnd = 6;
        bool ok = true;
        for (unsigned slot = 1; slot < 78; ++slot) {
            const std::uint8_t* p = directory + slot * 26;
            const unsigned n = p[6];
            if (!n) continue;
            const unsigned start = word(p), end = word(p + 2), tail = word(p + 22);
            if (n > 15 || start < previousEnd || end <= start || end > total || tail > 512) {
                ok = false;
                break;
            }
            File file;
            file.name.assign(reinterpret_cast<const char*>(p + 7), n);
            for (char c : file.name)
                if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7e ||
                    c == '/' || c == '\\') ok = false;
            if (!ok || !names.insert(folded(file.name)).second) {
                ok = false;
                break;
            }
            file.start = start;
            file.length = std::int64_t(end - start - 1) * 512 + tail;
            files.push_back(file);
            previousEnd = end;
        }
        if (!ok || files.size() != expected) continue;
        blocks_ = blocks;
        files_ = std::move(files);
        volume_.assign(reinterpret_cast<const char*>(directory + 7), directory[6]);
        dosOrder_ = order != 0;
        valid_ = true;
        return;
    }
    error_ = "Invalid Apple Pascal volume directory";
}

std::string PascalReader::friendlyName() const {
    return "Apple Pascal " + volume_ + (dosOrder_ ? " (DOS sector order)" : "");
}

std::vector<DiscEntry> PascalReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    if (!valid_ || (!path.empty() && path != "/")) return result;
    for (const File& file : files_) result.push_back(DiscEntry(file.name, false, file.length));
    return result;
}

ByteStorePtr PascalReader::openFile(const std::string& path) const {
    if (!valid_) return {};
    const std::string name = folded(path);
    for (const File& file : files_)
        if (folded(file.name) == name)
            return std::make_shared<SubStore>(blocks_, std::int64_t(file.start) * 512, file.length);
    return {};
}

}  // namespace fs
}  // namespace peare

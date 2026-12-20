#include "AcornDfsReader.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <limits>
#include <set>

namespace peare {
namespace fs {
namespace {

unsigned word(const std::uint8_t* p) {
    return unsigned(p[0]) | (unsigned(p[1]) << 8);
}

bool validTextByte(std::uint8_t value) {
    return value == 0 || (value >= 32 && value <= 126);
}

std::string normalPath(std::string path) {
    while (!path.empty() && path[0] == '/') path.erase(0, 1);
    while (!path.empty() && path[path.size() - 1] == '/') path.erase(path.size() - 1);
    return path;
}

bool equalAscii(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::toupper(static_cast<unsigned char>(a[i])) !=
            std::toupper(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

class DfsFileStore final : public IByteStore {
public:
    DfsFileStore(std::int64_t size, std::function<int(std::int64_t, std::uint8_t*, int)> read)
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

AcornDfsReader::AcornDfsReader(ByteStorePtr image, bool watford)
    : image_(std::move(image)), watford_(watford) {
    if (!image_ || image_->capacity() < 512) {
        error_ = "Image is too short for an Acorn DFS catalog";
        return;
    }

    Side primary;
    if (!parseCatalog(0, false, false, 0, &primary)) {
        error_ = "Invalid Acorn DFS catalog";
        return;
    }
    const std::uint64_t sideBytes = std::uint64_t(primary.sectorCount) * 256;
    const std::uint64_t imageBytes = static_cast<std::uint64_t>(image_->capacity());

    if (imageBytes == sideBytes * 2) {
        for (unsigned order = 0; order < 2; ++order) {
            Side second;
            if (!parseCatalog(1, true, order != 0, primary.sectorCount, &second)) continue;
            sides_[0] = primary;
            sides_[1] = second;
            sideCount_ = 2;
            doubleSided_ = true;
            interleaved_ = order != 0;
            valid_ = true;
            return;
        }
    }

    if (imageBytes <= sideBytes && imageBytes >= 512) {
        sides_[0] = primary;
        sideCount_ = 1;
        valid_ = true;
        return;
    }
    error_ = "Acorn DFS image size does not match its catalog";
}

bool AcornDfsReader::hasHeader(const ByteStorePtr& image) {
    return AcornDfsReader(image).valid();
}

bool AcornDfsReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    if (!data || size > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) return false;
    return hasHeader(std::make_shared<MemoryStore>(data, size));
}

bool AcornDfsReader::hasWatfordHeader(const ByteStorePtr& image) {
    return AcornDfsReader(image, true).valid();
}

bool AcornDfsReader::hasWatfordPrefix(const std::uint8_t* data, std::size_t size) {
    if (!data || size > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) return false;
    return hasWatfordHeader(std::make_shared<MemoryStore>(data, size));
}

std::string AcornDfsReader::friendlyName() const {
    if (!valid_) return "Acorn DFS";
    const unsigned tracks = sides_[0].sectorCount / 10;
    std::string name = watford_ ? "Watford DFS " : "Acorn DFS ";
    name += std::to_string(tracks) + "-track";
    if (doubleSided_) name += interleaved_ ? " double-sided (interleaved)" : " double-sided (sequential)";
    else name += " single-sided";
    return name;
}

std::uint64_t AcornDfsReader::sectorOffset(unsigned side, unsigned sector) const {
    if (!doubleSided_) return std::uint64_t(sector) * 256;
    if (interleaved_)
        return (std::uint64_t(sector / 10) * 20 + side * 10 + sector % 10) * 256;
    return (std::uint64_t(side) * sides_[side].sectorCount + sector) * 256;
}

bool AcornDfsReader::readSector(unsigned side, unsigned sector, std::uint8_t* dst) const {
    if (!image_ || !dst || side >= sideCount_ || sector >= sides_[side].sectorCount) return false;
    return image_->readExactlyChecked(sectorOffset(side, sector), dst, 256);
}

bool AcornDfsReader::parseCatalog(unsigned side, bool doubleSided, bool interleaved,
                                  unsigned expectedSectors, Side* out) const {
    if (!image_ || !out || side > 1) return false;
    const std::uint64_t catalogOffset = doubleSided
        ? (interleaved ? std::uint64_t(side) * 10 * 256
                       : std::uint64_t(side) * expectedSectors * 256)
        : 0;
    std::uint8_t catalog[512];
    if (!image_->readExactlyChecked(catalogOffset, catalog, sizeof(catalog))) return false;
    for (unsigned i = 0; i < 8; ++i) if (!validTextByte(catalog[i])) return false;
    for (unsigned i = 0; i < 4; ++i) if (!validTextByte(catalog[256 + i])) return false;

    const unsigned countByte = catalog[261];
    const unsigned sectorCount = ((catalog[262] & (watford_ ? 7 : 3)) << 8) | catalog[263];
    if (countByte > 248 || countByte % 8 != 0 ||
        (catalog[262] & (watford_ ? 0xc8 : 0xcc)) != 0 ||
        sectorCount < 2 || sectorCount % 10 != 0 ||
        (expectedSectors && sectorCount != expectedSectors)) return false;

    std::uint8_t secondCatalog[512];
    unsigned secondCount = 0;
    if (watford_) {
        const std::uint64_t secondOffset = doubleSided
            ? (interleaved ? (std::uint64_t(2 / 10) * 20 + side * 10 + 2 % 10) * 256
                           : (std::uint64_t(side) * expectedSectors + 2) * 256)
            : std::uint64_t(2) * 256;
        if (sectorCount < 4 || !image_->readExactlyChecked(secondOffset, secondCatalog,
                                                            sizeof(secondCatalog))) return false;
        for (unsigned i = 0; i < 8; ++i) if (secondCatalog[i] != 0xaa) return false;
        for (unsigned i = 0; i < 4; ++i) if (secondCatalog[256 + i] != 0) return false;
        secondCount = secondCatalog[261];
        if (secondCount > 248 || secondCount % 8 != 0 ||
            secondCatalog[262] != catalog[262] || secondCatalog[263] != catalog[263]) return false;
    }

    const std::uint64_t sideBytes = std::uint64_t(sectorCount) * 256;
    if (doubleSided) {
        if (image_->capacity() < std::int64_t(sideBytes * 2)) return false;
    }

    Side parsed;
    parsed.sectorCount = sectorCount;
    parsed.number = side;
    std::set<std::string> names;
    std::uint64_t highestEnd = watford_ ? 4 : 2;
    const unsigned catalogs = watford_ ? 2 : 1;
    for (unsigned section = 0; section < catalogs; ++section) {
        const std::uint8_t* source = section == 0 ? catalog : secondCatalog;
        const unsigned sectionCount = (section == 0 ? countByte : secondCount) / 8;
        for (unsigned i = 0; i < sectionCount; ++i) {
            const std::uint8_t* nameRecord = source + 8 + i * 8;
            const std::uint8_t* details = source + 264 + i * 8;
            std::string name;
            bool padding = false;
            for (unsigned n = 0; n < 7; ++n) {
                std::uint8_t value = nameRecord[n];
                if (value & 0x80) {
                    if (!watford_ || (n != 5 && n != 6)) return false;
                    value &= 0x7f;
                }
                if (value == ' ') { padding = true; continue; }
                if (!validTextByte(value) || value == 0 || padding) return false;
                name.push_back(static_cast<char>(value));
            }
            const std::uint8_t directoryByte = nameRecord[7];
            const std::uint8_t directoryValue = directoryByte & 0x7f;
            if (name.empty() || !validTextByte(directoryValue) || directoryValue == 0 ||
                directoryValue == '/' || directoryValue == '\\') return false;
            std::string directory(1, static_cast<char>(directoryValue));
            std::string unique = directory + "." + name;
            for (std::size_t n = 0; n < unique.size(); ++n)
                unique[n] = static_cast<char>(std::toupper(static_cast<unsigned char>(unique[n])));
            if (!names.insert(unique).second) return false;

            const unsigned load = word(details) | (unsigned((details[6] >> 2) & 3) << 16);
            const unsigned exec = word(details + 2) | (unsigned((details[6] >> 6) & 3) << 16);
            unsigned length = word(details + 4) | (unsigned((details[6] >> 4) & 3) << 16);
            unsigned start = details[7] | (unsigned(details[6] & 3) << 8);
            (void)load;
            (void)exec;
            if (watford_) {
                if (nameRecord[5] & 0x80) length |= 0x40000;
                if (nameRecord[6] & 0x80) start |= 0x400;
            }
            const unsigned firstDataSector = watford_ ? 4 : 2;
            if (length && (start < firstDataSector ||
                           std::uint64_t(start) + (length + 255) / 256 > sectorCount))
                return false;
            if (length) highestEnd = std::max(highestEnd, std::uint64_t(start) + (length + 255) / 256);
            File file;
            file.directory = directory;
            file.name = name;
            file.length = length;
            file.startSector = start;
            parsed.files.push_back(file);
        }
    }
    if (highestEnd > (watford_ ? 4 : 2)) {
        const unsigned lastSector = static_cast<unsigned>(highestEnd - 1);
        std::uint64_t lastOffset = std::uint64_t(lastSector) * 256;
        if (doubleSided && interleaved)
            lastOffset = (std::uint64_t(lastSector / 10) * 20 + side * 10 + lastSector % 10) * 256;
        else if (doubleSided)
            lastOffset += std::uint64_t(side) * expectedSectors * 256;
        if (image_->capacity() < std::int64_t(lastOffset + 256)) return false;
    }
    if (!doubleSided && image_->capacity() < std::int64_t(highestEnd * 256)) {
        return false;
    }
    *out = parsed;
    return true;
}

std::vector<DiscEntry> AcornDfsReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    if (!valid_) return result;
    const std::string normalized = normalPath(path);
    if (normalized.empty()) {
        result.push_back(DiscEntry("Drive 0", true, 0));
        if (doubleSided_) result.push_back(DiscEntry("Drive 2", true, 0));
        return result;
    }
    unsigned side = 0;
    if (normalized == "Drive 2") {
        if (!doubleSided_) return result;
        side = 1;
    } else if (normalized != "Drive 0") {
        const std::size_t slash = normalized.find('/');
        if (slash == std::string::npos) return result;
        const std::string drive = normalized.substr(0, slash);
        if (drive == "Drive 2" && doubleSided_) side = 1;
        else if (drive != "Drive 0") return result;
        const std::string directory = normalized.substr(slash + 1);
        if (directory.find('/') != std::string::npos || directory.size() != 1) return result;
        for (std::size_t i = 0; i < sides_[side].files.size(); ++i) {
            const File& file = sides_[side].files[i];
            if (equalAscii(file.directory, directory)) result.push_back(DiscEntry(file.name, false, file.length));
        }
        return result;
    }
    std::set<std::string> directories;
    for (std::size_t i = 0; i < sides_[side].files.size(); ++i)
        directories.insert(sides_[side].files[i].directory);
    for (std::set<std::string>::const_iterator it = directories.begin(); it != directories.end(); ++it)
        result.push_back(DiscEntry(*it, true, 0));
    return result;
}

bool AcornDfsReader::resolve(const std::string& path, unsigned* side, File* file) const {
    if (!side || !file) return false;
    const std::string normalized = normalPath(path);
    const std::size_t first = normalized.find('/');
    if (first == std::string::npos) return false;
    const std::size_t second = normalized.find('/', first + 1);
    if (second == std::string::npos || normalized.find('/', second + 1) != std::string::npos) return false;
    const std::string drive = normalized.substr(0, first);
    if (drive == "Drive 2" && doubleSided_) *side = 1;
    else if (drive == "Drive 0") *side = 0;
    else return false;
    const std::string directory = normalized.substr(first + 1, second - first - 1);
    const std::string name = normalized.substr(second + 1);
    for (std::size_t i = 0; i < sides_[*side].files.size(); ++i) {
        const File& candidate = sides_[*side].files[i];
        if (equalAscii(candidate.directory, directory) && equalAscii(candidate.name, name)) {
            *file = candidate;
            return true;
        }
    }
    return false;
}

int AcornDfsReader::readFile(const File& file, unsigned side, std::int64_t pos,
                             std::uint8_t* dst, int count) const {
    if (!dst || pos < 0 || count <= 0 || pos >= file.length || side >= sideCount_) return 0;
    count = static_cast<int>(std::min<std::int64_t>(count, file.length - pos));
    const std::uint64_t offset = sectorOffset(side, file.startSector) + static_cast<std::uint64_t>(pos);
    if (!doubleSided_ || !interleaved_) return image_->read(offset, dst, count);
    int done = 0;
    while (done < count) {
        const std::uint64_t logical = std::uint64_t(file.startSector) * 256 + pos + done;
        const unsigned sector = static_cast<unsigned>(logical / 256);
        const unsigned within = static_cast<unsigned>(logical % 256);
        const int length = std::min(count - done, 256 - static_cast<int>(within));
        if (!image_->readExactlyChecked(sectorOffset(side, sector) + within, dst + done, length)) break;
        done += length;
    }
    return done;
}

ByteStorePtr AcornDfsReader::openFile(const std::string& path) const {
    unsigned side = 0;
    File file;
    if (!valid_ || !resolve(path, &side, &file)) return {};
    const AcornDfsReader reader(*this);
    return std::make_shared<DfsFileStore>(file.length,
        [reader, file, side](std::int64_t pos, std::uint8_t* dst, int count) {
            return reader.readFile(file, side, pos, dst, count);
        });
}

}  // namespace fs
}  // namespace peare

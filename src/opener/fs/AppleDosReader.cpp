#include "AppleDosReader.h"

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <set>

namespace peare {
namespace fs {
namespace {

unsigned word(const std::uint8_t* p) {
    return unsigned(p[0]) | (unsigned(p[1]) << 8);
}

const unsigned dosSectors[16] = {0, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 15};

bool sectorOffset(unsigned track, unsigned sector, unsigned sectorsPerTrack,
                  bool prodosOrder, std::uint64_t* offset) {
    if (!offset || sector >= sectorsPerTrack) return false;
    if (!prodosOrder) {
        *offset = (std::uint64_t(track) * sectorsPerTrack + sector) * 256;
        return true;
    }
    if (sectorsPerTrack != 16) return false;
    for (unsigned i = 0; i < 16; ++i) {
        if (dosSectors[i] == sector) {
            *offset = (std::uint64_t(track) * 16 + i) * 256;
            return true;
        }
    }
    return false;
}

bool validVtoc(const std::uint8_t* v, std::uint64_t imageSize, unsigned spt,
               unsigned* tracks, unsigned* version) {
    if (!v) return false;
    const unsigned trackCount = v[0x34];
    const unsigned sectorCount = v[0x35];
    const unsigned bytesPerSector = word(v + 0x36);
    const unsigned vtocVersion = v[3];
    const unsigned catalogTrack = v[1], catalogSector = v[2];
    if ((spt != 13 && spt != 16 && spt != 32) || trackCount < 18 || trackCount > 80 ||
        sectorCount != spt || bytesPerSector != 256 ||
        (vtocVersion != 2 && vtocVersion != 3) ||
        (spt == 13 && vtocVersion != 2) || (spt == 16 && vtocVersion != 3) ||
        v[0] != (vtocVersion == 2 ? 2 : 4) || v[0x27] != 122 ||
        catalogTrack >= trackCount || catalogSector >= spt || catalogTrack == 0)
        return false;
    if (std::uint64_t(trackCount) * spt * 256 != imageSize) return false;
    *tracks = trackCount;
    *version = vtocVersion;
    return true;
}

bool sameName(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::toupper(static_cast<unsigned char>(a[i])) !=
            std::toupper(static_cast<unsigned char>(b[i]))) return false;
    return true;
}

class DosFileStore final : public IByteStore {
public:
    DosFileStore(std::int64_t size, std::function<int(std::int64_t, std::uint8_t*, int)> read)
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

bool AppleDosReader::hasPrefix(const std::uint8_t* data, std::size_t size) {
    if (!data) return false;
    for (unsigned spt : {13u, 16u, 32u}) {
        for (unsigned order = 0; order < (spt == 16 ? 2u : 1u); ++order) {
            std::uint64_t offset = 0;
            unsigned tracks = 0, version = 0;
            if (sectorOffset(17, 0, spt, order != 0, &offset) && offset + 256 <= size &&
                validVtoc(data + offset, size, spt, &tracks, &version)) return true;
        }
    }
    return false;
}

bool AppleDosReader::hasHeader(const ByteStorePtr& image) {
    if (!image) return false;
    std::uint8_t vtoc[256];
    for (unsigned spt : {13u, 16u, 32u}) {
        const unsigned trackCount = unsigned(image->capacity() / (std::int64_t(spt) * 256));
        if (std::int64_t(trackCount) * spt * 256 != image->capacity()) continue;
        for (unsigned order = 0; order < (spt == 16 ? 2u : 1u); ++order) {
            std::uint64_t offset = 0;
            unsigned tracks = 0, version = 0;
            if (sectorOffset(17, 0, spt, order != 0, &offset) &&
                image->readExactlyChecked(offset, vtoc, sizeof(vtoc)) &&
                validVtoc(vtoc, std::uint64_t(image->capacity()), spt, &tracks, &version)) {
                return true;
            }
        }
    }
    return false;
}

AppleDosReader::AppleDosReader(ByteStorePtr image) : image_(std::move(image)) {
    std::uint8_t vtoc[256];
    for (unsigned spt : {13u, 16u, 32u}) {
        if (!image_ || image_->capacity() % (std::int64_t(spt) * 256)) continue;
        for (unsigned order = 0; order < (spt == 16 ? 2u : 1u); ++order) {
            std::uint64_t offset = 0;
            unsigned tracks = 0, version = 0;
            if (!sectorOffset(17, 0, spt, order != 0, &offset) ||
                !image_->readExactlyChecked(offset, vtoc, sizeof(vtoc)) ||
                !validVtoc(vtoc, std::uint64_t(image_->capacity()), spt, &tracks, &version)) continue;
            tracks_ = tracks;
            sectorsPerTrack_ = spt;
            version_ = version;
            prodosOrder_ = order != 0;
            std::vector<Node> files;
            if (!catalog(&files)) continue;
            valid_ = true;
            return;
        }
    }
    error_ = "Invalid Apple DOS volume table of contents or catalog";
}

std::string AppleDosReader::friendlyName() const {
    return std::string("Apple DOS 3.") + (version_ == 2 ? "2" : "3") +
           (prodosOrder_ ? " (ProDOS block order)" : "");
}

bool AppleDosReader::readSector(unsigned track, unsigned sector, std::uint8_t* dst) const {
    std::uint64_t offset = 0;
    return image_ && dst && track < tracks_ && sector < sectorsPerTrack_ &&
           sectorOffset(track, sector, sectorsPerTrack_, prodosOrder_, &offset) &&
           image_->readExactlyChecked(offset, dst, 256);
}

bool AppleDosReader::fileSectors(const std::uint8_t* entry, Node* out) const {
    if (!entry || !out) return false;
    const unsigned firstTrack = entry[0], firstSector = entry[1];
    const unsigned storedSectors = word(entry + 33);
    if (firstTrack == 0 || firstTrack == 0xff || firstTrack >= tracks_ ||
        firstSector >= sectorsPerTrack_) return false;
    std::map<unsigned, Sector> dataSectors;
    std::set<unsigned> seen;
    unsigned listTrack = firstTrack, listSector = firstSector, listCount = 0;
    while (listTrack) {
        if (listTrack >= tracks_ || listSector >= sectorsPerTrack_ ||
            !seen.insert(listTrack * sectorsPerTrack_ + listSector).second) return false;
        std::uint8_t list[256];
        if (!readSector(listTrack, listSector, list)) return false;
        ++listCount;
        const unsigned start = word(list + 5);
        if (start > 0xffff - 121) return false;
        for (unsigned i = 0; i < 122; ++i) {
            const unsigned track = list[12 + i * 2];
            const unsigned sector = list[13 + i * 2];
            if (!track) continue;
            if (track >= tracks_ || sector >= sectorsPerTrack_) return false;
            Sector dataSector;
            dataSector.track = track;
            dataSector.number = sector;
            if (!dataSectors.insert(std::make_pair(start + i, dataSector)).second) return false;
        }
        listTrack = list[1];
        listSector = list[2];
    }
    if (listCount > storedSectors || dataSectors.size() + listCount != storedSectors)
        return false;
    unsigned count = 0;
    if (!dataSectors.empty()) count = dataSectors.rbegin()->first + 1;
    if (count > tracks_ * sectorsPerTrack_) return false;
    out->sectors.assign(count, Sector());
    for (std::map<unsigned, Sector>::const_iterator it = dataSectors.begin();
         it != dataSectors.end(); ++it) out->sectors[it->first] = it->second;

    out->type = entry[2] & 0x7f;
    out->locked = (entry[2] & 0x80) != 0;
    out->length = std::uint32_t(count) * 256;
    out->offset = 0;
    std::uint8_t header[4] = {};
    if ((out->type == 1 || out->type == 2) && count) {
        if (readNode(*out, 0, header, 2) != 2) return false;
        out->offset = 2;
        out->length = word(header);
    } else if (out->type == 4 && count) {
        if (readNode(*out, 0, header, 4) != 4) return false;
        out->loadAddress = word(header);
        out->offset = 4;
        out->length = word(header + 2);
    } else if (out->type == 0 && count) {
        std::uint8_t sector[256];
        for (unsigned i = 0; i < count; ++i) {
            if (i >= out->sectors.size()) return false;
            if (!out->sectors[i].track) {
                out->length = i * 256;
                return true;
            }
            if (!readSector(out->sectors[i].track, out->sectors[i].number, sector)) return false;
            for (unsigned j = 0; j < 256; ++j) {
                if (!sector[j]) {
                    out->length = i * 256 + j;
                    return true;
                }
            }
        }
    }
    if (out->offset > out->sectors.size() * 256 ||
        out->length > out->sectors.size() * 256 - out->offset) return false;
    return true;
}

bool AppleDosReader::catalog(std::vector<Node>* out) const {
    if (!out) return false;
    std::uint8_t vtoc[256];
    if (!readSector(17, 0, vtoc)) return false;
    unsigned track = vtoc[1], sector = vtoc[2];
    std::set<unsigned> seen;
    while (track) {
        if (track >= tracks_ || sector >= sectorsPerTrack_ ||
            !seen.insert(track * sectorsPerTrack_ + sector).second) return false;
        std::uint8_t data[256];
        if (!readSector(track, sector, data)) return false;
        for (unsigned i = 0; i < 7; ++i) {
            const std::uint8_t* record = data + 11 + i * 35;
            const unsigned keyTrack = record[0];
            if (!keyTrack || keyTrack == 0xff) continue;
            Node node;
            node.name.assign(reinterpret_cast<const char*>(record + 3), 30);
            for (std::size_t n = 0; n < node.name.size(); ++n)
                node.name[n] = char(static_cast<unsigned char>(node.name[n]) & 0x7f);
            while (!node.name.empty() && node.name[node.name.size() - 1] == ' ')
                node.name.erase(node.name.size() - 1);
            if (node.name.empty() || node.name.find('/') != std::string::npos ||
                !fileSectors(record, &node)) return false;
            out->push_back(node);
        }
        track = data[1];
        sector = data[2];
    }
    return true;
}

bool AppleDosReader::resolve(const std::string& path, Node* out) const {
    if (!out) return false;
    std::string name = path;
    while (!name.empty() && name[0] == '/') name.erase(0, 1);
    while (!name.empty() && name[name.size() - 1] == '/') name.erase(name.size() - 1);
    if (name.empty() || name.find('/') != std::string::npos) return false;
    std::vector<Node> files;
    if (!catalog(&files)) return false;
    for (std::size_t i = 0; i < files.size(); ++i) {
        if (sameName(files[i].name, name)) {
            *out = files[i];
            return true;
        }
    }
    return false;
}

std::vector<DiscEntry> AppleDosReader::list(const std::string& path) const {
    std::vector<DiscEntry> result;
    if (!valid_ || (!path.empty() && path != "/")) return result;
    std::vector<Node> files;
    if (!catalog(&files)) return result;
    for (std::size_t i = 0; i < files.size(); ++i) {
        const Node& node = files[i];
        DiscEntry entry(node.name, false, node.length);
        result.push_back(entry);
    }
    return result;
}

int AppleDosReader::readNode(const Node& node, std::int64_t pos, std::uint8_t* dst, int count) const {
    if (pos < 0 || !dst || count <= 0 || pos >= node.length) return 0;
    count = static_cast<int>(std::min<std::int64_t>(count, node.length - pos));
    int done = 0;
    while (done < count) {
        const std::uint64_t at = std::uint64_t(pos + done) + node.offset;
        const unsigned index = unsigned(at / 256), within = unsigned(at % 256);
        const int n = std::min(count - done, int(256 - within));
        if (index >= node.sectors.size()) break;
        const Sector& sector = node.sectors[index];
        if (!sector.track) std::fill(dst + done, dst + done + n, std::uint8_t(0));
        else {
            std::uint8_t buffer[256];
            if (!readSector(sector.track, sector.number, buffer)) break;
            std::copy(buffer + within, buffer + within + n, dst + done);
        }
        done += n;
    }
    return done;
}

ByteStorePtr AppleDosReader::openFile(const std::string& path) const {
    Node node;
    if (!valid_ || !resolve(path, &node)) return {};
    const AppleDosReader reader(*this);
    return std::make_shared<DosFileStore>(node.length,
        [reader, node](std::int64_t pos, std::uint8_t* dst, int count) {
            return reader.readNode(node, pos, dst, count);
        });
}

}  // namespace fs
}  // namespace peare

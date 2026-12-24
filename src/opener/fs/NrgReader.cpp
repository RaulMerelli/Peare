#include "NrgReader.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace peare {
namespace fs {
namespace {

std::uint32_t be32(const std::uint8_t* p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
}

std::uint64_t be64(const std::uint8_t* p) {
    return (std::uint64_t(be32(p)) << 32) | be32(p + 4);
}

bool readAt(const IByteStore& source, std::uint64_t offset, std::uint8_t* data, int size) {
    return offset <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) &&
           source.readExactlyChecked(static_cast<std::int64_t>(offset), data, size);
}

std::uint32_t sectorSizeForMode(std::uint32_t mode) {
    switch (mode) {
    case 0:
    case 2: return 2048;
    case 3:
    case 6:
    case 0x20: return 2336;
    case 7: return 2352;
    default: return 0;
    }
}

bool validTrack(const IByteStore& source, const NrgTrack& track) {
    return track.number >= 1 && track.number <= 99 && track.sectorSize != 0 &&
           track.length != 0 && track.length % track.sectorSize == 0 &&
           track.offset <= static_cast<std::uint64_t>(source.capacity()) &&
           track.length <= static_cast<std::uint64_t>(source.capacity()) - track.offset;
}

bool parseCueChunk(const std::uint8_t* data, std::uint32_t size,
                   std::vector<NrgCuePoint>* cuePoints) {
    if (size % 8 != 0 || size / 8 > 2048) return false;
    for (std::uint32_t pos = 0; pos < size; pos += 8) {
        NrgCuePoint point;
        point.type = data[pos];
        point.track = data[pos + 1];
        point.addressControl = data[pos + 2];
        point.reserved = data[pos + 3];
        point.lsn = be32(data + pos + 4);
        if (point.track != 0 && point.track != 0xaa && point.track > 0x99)
            return false;
        cuePoints->push_back(point);
    }
    return true;
}

}  // namespace

bool hasNrgFooter(const IByteStore& source) {
    if (source.capacity() < 12 || !source.cheapRandomAccess()) return false;
    std::uint8_t footer[12];
    if (!readAt(source, std::uint64_t(source.capacity() - 12), footer, sizeof(footer))) return false;
    const bool nero = std::memcmp(footer + 4, "NERO", 4) == 0;
    const bool nero5 = std::memcmp(footer, "NER5", 4) == 0;
    if (!nero && !nero5) return false;
    const std::uint64_t start = nero ? be32(footer + 8) : be64(footer + 4);
    return start < std::uint64_t(source.capacity() - 12);
}

bool openNrg(const ByteStorePtr& source, NrgImage* image, std::string* error) {
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (!source || !image || !source->cheapRandomAccess() || source->capacity() < 12)
        return fail("NRG source is missing or too small");

    std::uint8_t footer[12];
    const std::uint64_t fileSize = static_cast<std::uint64_t>(source->capacity());
    if (!readAt(*source, fileSize - sizeof(footer), footer, sizeof(footer)))
        return fail("Cannot read NRG footer");
    const bool nero = std::memcmp(footer + 4, "NERO", 4) == 0;
    const bool nero5 = std::memcmp(footer, "NER5", 4) == 0;
    if (!nero && !nero5) return fail("Missing NERO or NER5 footer");
    const std::uint64_t chunkStart = nero ? be32(footer + 8) : be64(footer + 4);
    if (chunkStart >= fileSize - sizeof(footer) || fileSize - chunkStart > 64 * 1024 * 1024)
        return fail("NRG chunk chain offset or size is invalid");

    NrgImage parsed;
    parsed.nero5 = nero5;
    std::uint64_t pos = chunkStart;
    bool ended = false;
    while (pos < fileSize - sizeof(footer)) {
        std::uint8_t header[8];
        if (!readAt(*source, pos, header, sizeof(header))) return fail("Truncated NRG chunk header");
        const std::uint32_t length = be32(header + 4);
        const std::uint64_t dataPos = pos + sizeof(header);
        if (length > fileSize - sizeof(footer) - dataPos) return fail("NRG chunk exceeds the metadata area");
        const bool cueChunk = std::memcmp(header, "CUEX", 4) == 0 ||
                              std::memcmp(header, "CUES", 4) == 0;
        const bool etnf = std::memcmp(header, "ETNF", 4) == 0;
        const bool etn2 = std::memcmp(header, "ETN2", 4) == 0;
        const bool daoi = std::memcmp(header, "DAOI", 4) == 0;
        const bool daox = std::memcmp(header, "DAOX", 4) == 0;
        const bool sinf = std::memcmp(header, "SINF", 4) == 0;
        const bool mtyp = std::memcmp(header, "MTYP", 4) == 0;
        if (cueChunk || etnf || etn2 || daoi || daox || sinf || mtyp) {
            if (length > 32 * 1024 * 1024) return fail("NRG metadata chunk is too large");
            std::vector<std::uint8_t> data(length);
            if (length && !readAt(*source, dataPos, data.data(), static_cast<int>(length)))
                return fail("Truncated NRG metadata chunk");
            if (cueChunk && !parseCueChunk(data.data(), length, &parsed.cuePoints))
                return fail("Invalid NRG cue table");
            if (sinf) {
                if (length != 4) return fail("Invalid NRG session information");
                const std::uint32_t sessions = be32(data.data());
                if (sessions == 0 || sessions > 99) return fail("Invalid NRG session count");
                parsed.sessions = sessions;
            } else if (mtyp) {
                if (length != 4) return fail("Invalid NRG media type");
                parsed.mediaType = be32(data.data());
            } else if (etnf || etn2) {
                const std::uint32_t entrySize = etnf ? 20 : 32;
                if (length == 0 || length % entrySize != 0 || length / entrySize > 99 ||
                    parsed.tracks.size() + length / entrySize > 99)
                    return fail("Invalid NRG track table length");
                const std::uint32_t table = ++parsed.trackTables;
                for (std::uint32_t i = 0; i < length / entrySize; ++i) {
                    const std::uint8_t* item = data.data() + std::size_t(i) * entrySize;
                    NrgTrack track;
                    track.number = static_cast<std::uint32_t>(parsed.tracks.size()) + 1;
                    track.table = table;
                    track.offset = etnf ? be32(item) : be64(item);
                    track.length = etnf ? be32(item + 4) : be64(item + 8);
                    track.mode = be32(item + (etnf ? 8 : 16));
                    track.startLsn = be32(item + (etnf ? 12 : 20));
                    track.sectorSize = sectorSizeForMode(track.mode);
                    if (!validTrack(*source, track)) return fail("NRG track points outside the image or has an unsupported mode");
                    parsed.tracks.push_back(track);
                }
            } else if (daoi || daox) {
                const std::uint32_t trackSize = daoi ? 30 : 42;
                if (length < 22 || (length - 22) % trackSize != 0)
                    return fail("Invalid NRG DAO track table length");
                const std::uint32_t first = data[20];
                const std::uint32_t last = data[21];
                const std::uint32_t count = (length - 22) / trackSize;
                if (first < 1 || last < first || last > 99 || last - first + 1 != count)
                    return fail("Invalid NRG DAO track numbers");
                if (parsed.tracks.size() + count > 99)
                    return fail("NRG track count exceeds the disc limit");
                const std::uint32_t table = ++parsed.trackTables;
                for (std::uint32_t i = 0; i < count; ++i) {
                    const std::uint8_t* item = data.data() + 22 + std::size_t(i) * trackSize;
                    const std::uint32_t mode = item[14];
                    const std::uint32_t sectorSize = sectorSizeForMode(mode);
                    const std::uint64_t index0 = daoi ? be32(item + 18) : be64(item + 18);
                    const std::uint64_t index1 = daoi ? be32(item + 22) : be64(item + 26);
                    const std::uint64_t end = daoi ? be32(item + 26) : be64(item + 34);
                    if (!sectorSize || index0 > index1 || index1 >= end)
                        return fail("Invalid NRG DAO track offsets or mode");
                    NrgTrack track;
                    track.number = first + i;
                    track.table = table;
                    track.mode = mode;
                    track.sectorSize = sectorSize;
                    track.offset = index0;
                    track.length = end - index0;
                    if (!validTrack(*source, track)) return fail("NRG DAO track exceeds the image");
                    parsed.tracks.push_back(track);
                }
            }
        }
        if (std::memcmp(header, "END!", 4) == 0) {
            if (length != 0) return fail("Invalid NRG end chunk");
            ended = true;
            break;
        }
        pos = dataPos + length;
        if (pos <= dataPos) return fail("NRG chunk offset overflow");
    }
    if (!ended || parsed.tracks.empty()) return fail("NRG metadata has no complete track table");
    std::sort(parsed.tracks.begin(), parsed.tracks.end(), [](const NrgTrack& a, const NrgTrack& b) {
        return a.number < b.number;
    });
    *image = std::move(parsed);
    if (error) error->clear();
    return true;
}

}  // namespace fs
}  // namespace peare

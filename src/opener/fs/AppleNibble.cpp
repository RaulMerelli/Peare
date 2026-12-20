#include "AppleNibble.h"

#include <array>

namespace peare {
namespace fs {
namespace {

const unsigned trackBytes = 6656;
const std::uint8_t codes53[] = {
    0xab, 0xad, 0xae, 0xaf, 0xb5, 0xb6, 0xb7, 0xba,
    0xbb, 0xbd, 0xbe, 0xbf, 0xd6, 0xd7, 0xda, 0xdb,
    0xdd, 0xde, 0xdf, 0xea, 0xeb, 0xed, 0xee, 0xef,
    0xf5, 0xf6, 0xf7, 0xfa, 0xfb, 0xfd, 0xfe, 0xff
};
const std::uint8_t codes62[] = {
    0x96, 0x97, 0x9a, 0x9b, 0x9d, 0x9e, 0x9f, 0xa6,
    0xa7, 0xab, 0xac, 0xad, 0xae, 0xaf, 0xb2, 0xb3,
    0xb4, 0xb5, 0xb6, 0xb7, 0xb9, 0xba, 0xbb, 0xbc,
    0xbd, 0xbe, 0xbf, 0xcb, 0xcd, 0xce, 0xcf, 0xd3,
    0xd6, 0xd7, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde,
    0xdf, 0xe5, 0xe6, 0xe7, 0xe9, 0xea, 0xeb, 0xec,
    0xed, 0xee, 0xef, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6,
    0xf7, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff
};

struct Track {
    std::array<std::uint8_t, 6656> bytes;

    std::uint8_t at(unsigned pos) const { return bytes[pos % trackBytes]; }
    bool prolog(unsigned pos, std::uint8_t last) const {
        return at(pos) == 0xd5 && at(pos + 1) == 0xaa && at(pos + 2) == last;
    }
    bool next(unsigned& pos, std::uint8_t& value) const {
        for (unsigned n = 0; n < trackBytes; ++n) {
            value = at(pos++);
            if (value & 0x80) return true;
        }
        return false;
    }
};

unsigned decode44(std::uint8_t a, std::uint8_t b) {
    return ((unsigned(a) << 1) | 1) & b;
}

bool decodeData(const Track& track, unsigned pos, bool five, std::uint8_t* out) {
    const std::uint8_t* codes = five ? codes53 : codes62;
    const unsigned codeCount = five ? 32 : 64;
    std::array<int, 256> inverse;
    inverse.fill(-1);
    for (unsigned i = 0; i < codeCount; ++i) inverse[codes[i]] = int(i);
    const unsigned lowCount = five ? 154 : 86;
    std::array<std::uint8_t, 258> low = {};
    std::array<std::uint8_t, 256> high = {};
    std::uint8_t state = 0, byte;
    for (unsigned i = 0; i < lowCount; ++i) {
        if (!track.next(pos, byte) || inverse[byte] < 0) return false;
        state ^= std::uint8_t(inverse[byte]);
        if (five) {
            low[lowCount - 1 - i] = state;
        } else {
            low[i] = std::uint8_t(((state & 1) << 1) | ((state & 2) >> 1));
            low[i + 86] = std::uint8_t(((state & 4) >> 1) | ((state & 8) >> 3));
            low[i + 172] = std::uint8_t(((state & 16) >> 3) | ((state & 32) >> 5));
        }
    }
    for (unsigned i = 0; i < 256; ++i) {
        if (!track.next(pos, byte) || inverse[byte] < 0) return false;
        state ^= std::uint8_t(inverse[byte]);
        high[i] = state;
        if (!five) out[i] = std::uint8_t((state << 2) | low[i]);
    }
    if (!track.next(pos, byte) || inverse[byte] != state) return false;
    if (five) {
        for (int i = 50; i >= 0; --i) {
            const unsigned a = low[i], b = low[51 + i], c = low[102 + i];
            const unsigned pos = unsigned(50 - i) * 5;
            out[pos + 0] = (high[i] << 3) | ((a >> 2) & 7);
            out[pos + 1] = (high[51 + i] << 3) | ((b >> 2) & 7);
            out[pos + 2] = (high[102 + i] << 3) | ((c >> 2) & 7);
            out[pos + 3] = (high[153 + i] << 3) | ((a & 2) << 1) | (b & 2) | ((c & 2) >> 1);
            out[pos + 4] = (high[204 + i] << 3) | ((a & 1) << 2) | ((b & 1) << 1) | (c & 1);
        }
        out[255] = (high[255] << 3) | (low[153] & 7);
    }
    return true;
}

bool decodeTrack(const Track& track, unsigned number, unsigned sectors, std::uint8_t* out) {
    const unsigned physicalToDos[] = {0, 7, 14, 6, 13, 5, 12, 4, 11, 3, 10, 2, 9, 1, 8, 15};
    std::array<bool, 16> seen = {};
    unsigned found = 0;
    const std::uint8_t marker = sectors == 13 ? 0xb5 : 0x96;
    for (unsigned pos = 0; pos < trackBytes; ++pos) {
        if (!track.prolog(pos, marker)) continue;
        unsigned cursor = pos + 3, fields[4];
        for (unsigned i = 0; i < 4; ++i) {
            fields[i] = decode44(track.at(cursor), track.at(cursor + 1));
            cursor += 2;
        }
        if (fields[1] != number || fields[2] >= sectors ||
            (fields[0] ^ fields[1] ^ fields[2]) != fields[3] ||
            track.at(cursor) != 0xde || track.at(cursor + 1) != 0xaa) continue;
        const unsigned sector = fields[2];
        if (seen[sector]) return false;
        bool located = false;
        for (unsigned n = 0; n < trackBytes - 16; ++n, ++cursor) {
            if (track.prolog(cursor, marker)) break;
            if (!track.prolog(cursor, 0xad)) continue;
            const unsigned logical = sectors == 16 ? physicalToDos[sector] : sector;
            if (!decodeData(track, cursor + 3, sectors == 13, out + logical * 256)) return false;
            located = true;
            break;
        }
        if (!located) return false;
        seen[sector] = true;
        ++found;
    }
    return found == sectors;
}

}  // namespace

ByteStorePtr decodeAppleNibble(const ByteStorePtr& image) {
    if (!image || image->capacity() != 35 * trackBytes) return {};
    Track track;
    if (!image->readExactlyChecked(0, track.bytes.data(), trackBytes)) return {};
    unsigned sectors = 0;
    for (unsigned pos = 0; pos < trackBytes; ++pos) {
        if (track.prolog(pos, 0x96)) { sectors = 16; break; }
        if (track.prolog(pos, 0xb5)) { sectors = 13; break; }
    }
    if (!sectors) return {};
    std::vector<std::uint8_t> disk(35 * sectors * 256);
    for (unsigned t = 0; t < 35; ++t) {
        if (!image->readExactlyChecked(t * trackBytes, track.bytes.data(), trackBytes) ||
            !decodeTrack(track, t, sectors, disk.data() + t * sectors * 256)) return {};
    }
    return std::make_shared<MemoryStore>(std::move(disk));
}

}  // namespace fs
}  // namespace peare

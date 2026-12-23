#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace peare {
namespace compression {

enum class LzoState { Literal, ShortMatch, LongMatch };

inline bool readLzoLength(const std::vector<std::uint8_t>& src, std::size_t* pos, std::size_t base,
                   std::size_t* len) {
    std::size_t extra = 0;
    while (*pos < src.size() && src[*pos] == 0) {
        extra += 255;
        ++(*pos);
    }
    if (*pos >= src.size()) return false;
    *len = extra + src[(*pos)++] + base;
    return true;
}

inline bool copyLzoLiteral(const std::vector<std::uint8_t>& src, std::size_t* inPos,
                    std::vector<std::uint8_t>* out, std::size_t len,
                    std::size_t expected) {
    if (*inPos > src.size() || len > src.size() - *inPos) return false;
    if (out->size() > expected || len > expected - out->size()) return false;
    out->insert(out->end(), src.begin() + static_cast<std::ptrdiff_t>(*inPos),
                src.begin() + static_cast<std::ptrdiff_t>(*inPos + len));
    *inPos += len;
    return true;
}

inline bool copyLzoMatch(std::vector<std::uint8_t>* out, std::size_t distance, std::size_t len,
                  std::size_t expected) {
    if (distance == 0 || distance > out->size()) return false;
    if (out->size() > expected || len > expected - out->size()) return false;
    const std::size_t start = out->size() - distance;
    for (std::size_t i = 0; i < len; ++i) out->push_back((*out)[start + i]);
    return true;
}

inline std::vector<std::uint8_t> decompressLzo1xBlock(const std::vector<std::uint8_t>& src,
                                               std::size_t expected, bool allowRle = false,
                                               bool requireEnd = false) {
    std::vector<std::uint8_t> out;
    out.reserve(expected);
    if (src.empty()) return out;

    std::size_t inPos = 0;
    const bool rle = allowRle && src.size() >= 5 && src[0] == 17 && src[1] == 1;
    if (rle) inPos = 2;
    LzoState state = LzoState::Literal;
    const std::uint8_t first = src[inPos];
    if (first > 17) {
        ++inPos;
        const std::size_t litLen = std::size_t(first) - 17;
        if (!copyLzoLiteral(src, &inPos, &out, litLen, expected)) return std::vector<std::uint8_t>();
        state = first <= 20 ? LzoState::ShortMatch : LzoState::LongMatch;
    }

    while (inPos < src.size()) {
        const std::uint8_t op = src[inPos++];
        std::size_t matchLen = 0;
        std::size_t distance = 0;
        std::uint8_t literalBits = op;

        if (op <= 15) {
            if (state == LzoState::Literal) {
                std::size_t litLen = 0;
                if (op == 0) {
                    if (!readLzoLength(src, &inPos, 18, &litLen))
                        return std::vector<std::uint8_t>();
                } else {
                    litLen = std::size_t(op) + 3;
                }
                if (!copyLzoLiteral(src, &inPos, &out, litLen, expected))
                    return std::vector<std::uint8_t>();
                state = LzoState::LongMatch;
                continue;
            }
            matchLen = state == LzoState::ShortMatch ? 2 : 3;
            const std::size_t offset = state == LzoState::ShortMatch ? 1 : 2049;
            if (inPos >= src.size()) return std::vector<std::uint8_t>();
            distance = (std::size_t(src[inPos++]) << 2) + (op >> 2) + offset;
        } else if (op <= 31) {
            if (rle && (op & 0xf8) == 0x18 && inPos + 3 <= src.size() &&
                (src[inPos] & 0xfc) == 0xfc && src[inPos + 1] == 0xff) {
                const std::size_t run = 4 + (op & 7) + (std::size_t(src[inPos + 2]) << 3);
                const unsigned tail = src[inPos] & 3;
                inPos += 3;
                if (out.size() > expected || run > expected - out.size())
                    return std::vector<std::uint8_t>();
                out.insert(out.end(), run, 0);
                if (!copyLzoLiteral(src, &inPos, &out, tail, expected))
                    return std::vector<std::uint8_t>();
                state = tail ? LzoState::ShortMatch : LzoState::Literal;
                continue;
            }
            if ((op & 0x07) == 0) {
                if (!readLzoLength(src, &inPos, 9, &matchLen))
                    return std::vector<std::uint8_t>();
            } else {
                matchLen = std::size_t(op & 0x07) + 2;
            }
            if (inPos + 2 > src.size()) return std::vector<std::uint8_t>();
            const std::uint8_t sub = src[inPos];
            distance = (std::size_t((op & 0x08) >> 3) << 14) +
                       (std::size_t(src[inPos + 1]) << 6) + (sub >> 2) + 16384;
            inPos += 2;
            if (distance == 16384) {
                if (requireEnd && (op != 17 || sub != 0 || src[inPos - 1] != 0 ||
                                   inPos != src.size())) return std::vector<std::uint8_t>();
                return out.size() == expected ? out : std::vector<std::uint8_t>();
            }
            literalBits = sub;
        } else if (op <= 63) {
            if ((op & 0x1f) == 0) {
                if (!readLzoLength(src, &inPos, 33, &matchLen))
                    return std::vector<std::uint8_t>();
            } else {
                matchLen = std::size_t(op & 0x1f) + 2;
            }
            if (inPos + 2 > src.size()) return std::vector<std::uint8_t>();
            const std::uint8_t sub = src[inPos];
            distance = (std::size_t(src[inPos + 1]) << 6) + (sub >> 2) + 1;
            inPos += 2;
            literalBits = sub;
        } else {
            matchLen = (op & 0x20) ? 4 : 3;
            if (op >= 128) matchLen = std::size_t((op & 0x60) >> 5) + 5;
            if (inPos >= src.size()) return std::vector<std::uint8_t>();
            distance = (std::size_t(src[inPos++]) << 3) + ((op & 0x1c) >> 2) + 1;
        }

        if (!copyLzoMatch(&out, distance, matchLen, expected)) return std::vector<std::uint8_t>();
        const std::size_t litLen = literalBits & 0x03;
        if (litLen == 0) {
            state = LzoState::Literal;
        } else {
            if (!copyLzoLiteral(src, &inPos, &out, litLen, expected))
                return std::vector<std::uint8_t>();
            state = LzoState::ShortMatch;
        }
    }

    return !requireEnd && out.size() == expected ? out : std::vector<std::uint8_t>();
}

}  // namespace compression
}  // namespace peare

#include "Blake3.h"

#include <algorithm>
#include <array>

namespace peare {
namespace {

const std::uint32_t iv[8] = {
    0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
    0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19
};
const unsigned permutation[16] = {2, 6, 3, 10, 7, 0, 4, 13, 1, 11, 12, 5, 9, 14, 15, 8};

std::uint32_t rotate(std::uint32_t x, unsigned n)
{
    return (x >> n) | (x << (32 - n));
}

void mix(std::uint32_t* v, unsigned a, unsigned b, unsigned c, unsigned d,
         std::uint32_t x, std::uint32_t y)
{
    v[a] += v[b] + x; v[d] = rotate(v[d] ^ v[a], 16);
    v[c] += v[d]; v[b] = rotate(v[b] ^ v[c], 12);
    v[a] += v[b] + y; v[d] = rotate(v[d] ^ v[a], 8);
    v[c] += v[d]; v[b] = rotate(v[b] ^ v[c], 7);
}

struct Output {
    std::array<std::uint32_t, 8> cv;
    std::array<std::uint32_t, 16> words;
    std::uint64_t counter;
    std::uint32_t length;
    std::uint32_t flags;
};

std::array<std::uint32_t, 8> compress(const Output& o, bool root)
{
    std::uint32_t v[16], m[16];
    std::copy(o.cv.begin(), o.cv.end(), v);
    std::copy(iv, iv + 4, v + 8);
    const std::uint64_t counter = root ? 0 : o.counter;
    v[12] = std::uint32_t(counter); v[13] = std::uint32_t(counter >> 32);
    v[14] = o.length; v[15] = o.flags | (root ? 8U : 0U);
    std::copy(o.words.begin(), o.words.end(), m);
    for (unsigned round = 0; round < 7; ++round) {
        mix(v, 0, 4, 8, 12, m[0], m[1]); mix(v, 1, 5, 9, 13, m[2], m[3]);
        mix(v, 2, 6, 10, 14, m[4], m[5]); mix(v, 3, 7, 11, 15, m[6], m[7]);
        mix(v, 0, 5, 10, 15, m[8], m[9]); mix(v, 1, 6, 11, 12, m[10], m[11]);
        mix(v, 2, 7, 8, 13, m[12], m[13]); mix(v, 3, 4, 9, 14, m[14], m[15]);
        std::uint32_t next[16];
        for (unsigned i = 0; i < 16; ++i) next[i] = m[permutation[i]];
        std::copy(next, next + 16, m);
    }
    std::array<std::uint32_t, 8> result;
    for (unsigned i = 0; i < 8; ++i) result[i] = v[i] ^ v[i + 8];
    return result;
}

Output chunk(const std::uint8_t* data, std::size_t size, std::uint64_t index)
{
    Output o = {};
    std::copy(iv, iv + 8, o.cv.begin());
    std::size_t pos = 0;
    do {
        const std::size_t n = std::min<std::size_t>(64, size - pos);
        o.words.fill(0);
        for (std::size_t i = 0; i < n; ++i)
            o.words[i / 4] |= std::uint32_t(data[pos + i]) << (8 * (i % 4));
        o.counter = index;
        o.length = std::uint32_t(n);
        o.flags = (pos == 0 ? 1U : 0U) | (pos + n == size ? 2U : 0U);
        pos += n;
        if (pos == size) break;
        o.cv = compress(o, false);
    } while (true);
    return o;
}

Output subtree(const std::uint8_t* data, std::size_t size, std::uint64_t index)
{
    if (size <= 1024) return chunk(data, size, index);
    std::size_t leftChunks = 1;
    while (leftChunks <= (size - 1) / 2048) leftChunks *= 2;
    const std::size_t leftSize = leftChunks * 1024;
    const auto left = compress(subtree(data, leftSize, index), false);
    const auto right = compress(subtree(data + leftSize, size - leftSize, index + leftChunks), false);
    Output o = {};
    std::copy(iv, iv + 8, o.cv.begin());
    std::copy(left.begin(), left.end(), o.words.begin());
    std::copy(right.begin(), right.end(), o.words.begin() + 8);
    o.length = 64;
    o.flags = 4;
    return o;
}

}

std::array<std::uint8_t, 16> blake3_128(const std::uint8_t* data, std::size_t size)
{
    const auto words = compress(subtree(data, size, 0), true);
    std::array<std::uint8_t, 16> result;
    for (unsigned i = 0; i < 16; ++i)
        result[i] = std::uint8_t(words[i / 4] >> (8 * (i % 4)));
    return result;
}

}

#include "PeaModule.h"
#include "Compat.h"
#include "../compression/Crc32.h"
#include "../compression/third_party/lzma/Aes.h"
#include "../../common/compression/AesInitialization.h"
#include "../../common/compression/DeflateDecoder.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <vector>

namespace peare {
namespace {

const std::size_t kMaxArchiveSize = std::size_t(1024) * 1024 * 1024;
const std::size_t kMaxEntries = 1000000;
const std::uint32_t kMaxBlockSize = 64U * 1024U * 1024U;

std::uint16_t read16(const char* p)
{
    const std::uint8_t* b = reinterpret_cast<const std::uint8_t*>(p);
    return std::uint16_t(b[0]) | (std::uint16_t(b[1]) << 8);
}

std::uint32_t read32(const char* p)
{
    const std::uint8_t* b = reinterpret_cast<const std::uint8_t*>(p);
    return std::uint32_t(b[0]) | (std::uint32_t(b[1]) << 8) |
           (std::uint32_t(b[2]) << 16) | (std::uint32_t(b[3]) << 24);
}

std::uint64_t read64(const char* p)
{
    return std::uint64_t(read32(p)) |
           (std::uint64_t(read32(p + 4)) << 32);
}

int digestSize(int id)
{
    switch (id) {
    case 0: return 0;
    case 1: case 2: return 4;
    case 3: return 8;
    case 16: return 16;
    case 17: case 18: return 20;
    case 19: case 22: case 24: return 32;
    case 20: case 21: case 23: case 25: return 64;
    default: return -1;
    }
}

class Ripemd160 {
public:
    Ripemd160() { reset(); }

    void reset()
    {
        state_[0] = 0x67452301U;
        state_[1] = 0xefcdab89U;
        state_[2] = 0x98badcfeU;
        state_[3] = 0x10325476U;
        state_[4] = 0xc3d2e1f0U;
        totalBytes_ = 0;
        buffered_ = 0;
        buffer_.fill(0);
    }

    void update(const char* data, std::size_t size)
    {
        totalBytes_ += size;
        while (size != 0) {
            const std::size_t amount = std::min<std::size_t>(size, 64 - buffered_);
            std::memcpy(buffer_.data() + buffered_, data, amount);
            buffered_ += amount;
            data += amount;
            size -= amount;
            if (buffered_ == 64) {
                compress(buffer_.data());
                buffered_ = 0;
            }
        }
    }

    QByteArray digest() const
    {
        Ripemd160 final = *this;
        const std::uint64_t bitLength = final.totalBytes_ * 8;
        final.buffer_[final.buffered_++] = 0x80;
        if (final.buffered_ > 56) {
            std::fill(final.buffer_.begin() + final.buffered_, final.buffer_.end(), 0);
            final.compress(final.buffer_.data());
            final.buffered_ = 0;
        }
        std::fill(final.buffer_.begin() + final.buffered_, final.buffer_.begin() + 56, 0);
        for (unsigned i = 0; i < 8; ++i)
            final.buffer_[56 + i] = std::uint8_t(bitLength >> (i * 8));
        final.compress(final.buffer_.data());
        QByteArray output;
        output.reserve(20);
        for (unsigned i = 0; i < 5; ++i)
            for (unsigned j = 0; j < 4; ++j)
                output.append(char(final.state_[i] >> (j * 8)));
        return output;
    }

private:
    static std::uint32_t rotateLeft(std::uint32_t value, unsigned count)
    {
        return (value << count) | (value >> (32 - count));
    }

    static std::uint32_t function(unsigned round, std::uint32_t x,
                                  std::uint32_t y, std::uint32_t z)
    {
        switch (round) {
        case 0: return x ^ y ^ z;
        case 1: return (x & y) | (~x & z);
        case 2: return (x | ~y) ^ z;
        case 3: return (x & z) | (y & ~z);
        default: return x ^ (y | ~z);
        }
    }

    static std::uint32_t leftConstant(unsigned round)
    {
        static const std::uint32_t values[5] = {
            0x00000000U, 0x5a827999U, 0x6ed9eba1U, 0x8f1bbcdcU, 0xa953fd4eU
        };
        return values[round];
    }

    static std::uint32_t rightConstant(unsigned round)
    {
        static const std::uint32_t values[5] = {
            0x50a28be6U, 0x5c4dd124U, 0x6d703ef3U, 0x7a6d76e9U, 0x00000000U
        };
        return values[round];
    }

    void compress(const std::uint8_t* block)
    {
        static const std::uint8_t leftIndex[80] = {
            0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,7,4,13,1,10,6,15,3,12,0,9,5,2,14,11,8,
            3,10,14,4,9,15,8,1,2,7,0,6,13,11,5,12,1,9,11,10,0,8,12,4,13,3,7,15,14,5,6,2,
            4,0,5,9,7,12,2,10,14,1,3,8,11,6,15,13
        };
        static const std::uint8_t rightIndex[80] = {
            5,14,7,0,9,2,11,4,13,6,15,8,1,10,3,12,6,11,3,7,0,13,5,10,14,15,8,12,4,9,1,2,
            15,5,1,3,7,14,6,9,11,8,12,2,10,0,4,13,8,6,4,1,3,11,15,0,5,12,2,13,9,7,10,14,
            12,15,10,4,1,5,8,7,6,2,13,14,0,3,9,11
        };
        static const std::uint8_t leftShift[80] = {
            11,14,15,12,5,8,7,9,11,13,14,15,6,7,9,8,7,6,8,13,11,9,7,15,7,12,15,9,11,7,13,12,
            11,13,6,7,14,9,13,15,14,8,13,6,5,12,7,5,11,12,14,15,14,15,9,8,9,14,5,6,8,6,5,12,
            9,15,5,11,6,8,13,12,5,12,13,14,11,8,5,6
        };
        static const std::uint8_t rightShift[80] = {
            8,9,9,11,13,15,15,5,7,7,8,11,14,14,12,6,9,13,15,7,12,8,9,11,7,7,12,7,6,15,13,11,
            9,7,15,11,8,6,6,14,12,13,5,14,13,13,7,5,15,5,8,11,14,14,6,14,6,9,12,9,12,5,15,8,
            8,5,12,9,12,5,14,6,8,13,6,5,15,13,11,11
        };
        std::uint32_t words[16];
        for (unsigned i = 0; i < 16; ++i)
            words[i] = std::uint32_t(block[i * 4]) |
                       (std::uint32_t(block[i * 4 + 1]) << 8) |
                       (std::uint32_t(block[i * 4 + 2]) << 16) |
                       (std::uint32_t(block[i * 4 + 3]) << 24);
        std::uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3], e = state_[4];
        std::uint32_t aa = a, bb = b, cc = c, dd = d, ee = e;
        for (unsigned i = 0; i < 80; ++i) {
            const unsigned round = i / 16;
            std::uint32_t t = rotateLeft(a + function(round, b, c, d) +
                                         words[leftIndex[i]] + leftConstant(round), leftShift[i]) + e;
            a = e; e = d; d = rotateLeft(c, 10); c = b; b = t;
            const unsigned reverseRound = 4 - round;
            t = rotateLeft(aa + function(reverseRound, bb, cc, dd) +
                           words[rightIndex[i]] + rightConstant(round), rightShift[i]) + ee;
            aa = ee; ee = dd; dd = rotateLeft(cc, 10); cc = bb; bb = t;
        }
        const std::uint32_t t = state_[1] + c + dd;
        state_[1] = state_[2] + d + ee;
        state_[2] = state_[3] + e + aa;
        state_[3] = state_[4] + a + bb;
        state_[4] = state_[0] + b + cc;
        state_[0] = t;
    }

    std::array<std::uint32_t, 5> state_;
    std::uint64_t totalBytes_;
    std::size_t buffered_;
    std::array<std::uint8_t, 64> buffer_;
};

class Blake2 {
public:
    Blake2() : wordBits_(0), digestBytes_(0), buffered_(0), counter_(0) {}

    bool reset(int id)
    {
        static const std::uint64_t iv64[8] = {
            UINT64_C(0x6a09e667f3bcc908), UINT64_C(0xbb67ae8584caa73b),
            UINT64_C(0x3c6ef372fe94f82b), UINT64_C(0xa54ff53a5f1d36f1),
            UINT64_C(0x510e527fade682d1), UINT64_C(0x9b05688c2b3e6c1f),
            UINT64_C(0x1f83d9abfb41bd6b), UINT64_C(0x5be0cd19137e2179)
        };
        static const std::uint32_t iv32[8] = {
            0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
            0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
        };
        if (id != 24 && id != 25) return false;
        wordBits_ = id == 24 ? 32 : 64;
        digestBytes_ = id == 24 ? 32 : 64;
        buffered_ = 0;
        counter_ = 0;
        state_.fill(0);
        const std::uint64_t mask = wordBits_ == 32 ? UINT64_C(0xffffffff) : UINT64_MAX;
        for (unsigned i = 0; i < 8; ++i)
            state_[i] = (wordBits_ == 32 ? iv32[i] : iv64[i]) & mask;
        state_[0] ^= UINT64_C(0x01010000) | std::uint64_t(digestBytes_);
        buffer_.fill(0);
        return true;
    }

    void update(const char* data, std::size_t size)
    {
        const std::size_t blockSize = wordBits_ == 32 ? 64 : 128;
        while (size != 0) {
            const std::size_t available = blockSize - buffered_;
            if (size <= available) {
                std::memcpy(buffer_.data() + buffered_, data, size);
                buffered_ += size;
                return;
            }
            std::memcpy(buffer_.data() + buffered_, data, available);
            counter_ += blockSize;
            compress(buffer_.data(), false);
            data += available;
            size -= available;
            buffered_ = 0;
        }
    }

    QByteArray digest() const
    {
        Blake2 final = *this;
        const std::size_t blockSize = wordBits_ == 32 ? 64 : 128;
        final.counter_ += final.buffered_;
        std::fill(final.buffer_.begin() + final.buffered_,
                  final.buffer_.begin() + blockSize, 0);
        final.compress(final.buffer_.data(), true);
        QByteArray output;
        output.reserve(int(digestBytes_));
        for (unsigned i = 0; i < 8 && output.size() < int(digestBytes_); ++i) {
            for (unsigned j = 0; j < wordBits_ / 8 && output.size() < int(digestBytes_); ++j)
                output.append(char(final.state_[i] >> (j * 8)));
        }
        return output;
    }

private:
    static std::uint64_t rotateRight(std::uint64_t value, unsigned count,
                                     unsigned bits)
    {
        const std::uint64_t mask = bits == 32 ? UINT64_C(0xffffffff) : UINT64_MAX;
        value &= mask;
        return ((value >> count) | (value << (bits - count))) & mask;
    }

    void mix(std::uint64_t* v, unsigned a, unsigned b, unsigned c, unsigned d,
             std::uint64_t x, std::uint64_t y) const
    {
        const unsigned r1 = wordBits_ == 32 ? 16 : 32;
        const unsigned r2 = wordBits_ == 32 ? 12 : 24;
        const unsigned r3 = wordBits_ == 32 ? 8 : 16;
        const unsigned r4 = wordBits_ == 32 ? 7 : 63;
        const std::uint64_t mask = wordBits_ == 32 ? UINT64_C(0xffffffff) : UINT64_MAX;
        v[a] = (v[a] + v[b] + x) & mask;
        v[d] = rotateRight(v[d] ^ v[a], r1, wordBits_);
        v[c] = (v[c] + v[d]) & mask;
        v[b] = rotateRight(v[b] ^ v[c], r2, wordBits_);
        v[a] = (v[a] + v[b] + y) & mask;
        v[d] = rotateRight(v[d] ^ v[a], r3, wordBits_);
        v[c] = (v[c] + v[d]) & mask;
        v[b] = rotateRight(v[b] ^ v[c], r4, wordBits_);
    }

    void compress(const std::uint8_t* block, bool last)
    {
        static const std::uint8_t sigma[12][16] = {
            {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},
            {14,10,4,8,9,15,13,6,1,12,0,2,11,7,5,3},
            {11,8,12,0,5,2,15,13,10,14,3,6,7,1,9,4},
            {7,9,3,1,13,12,11,14,2,6,5,10,4,0,15,8},
            {9,0,5,7,2,4,10,15,14,1,11,12,6,8,3,13},
            {2,12,6,10,0,11,8,3,4,13,7,5,15,14,1,9},
            {12,5,1,15,14,13,4,10,0,7,6,3,9,2,8,11},
            {13,11,7,14,12,1,3,9,5,0,15,4,8,6,2,10},
            {6,15,14,9,11,3,0,8,12,2,13,7,1,4,10,5},
            {10,2,8,4,7,6,1,5,15,11,9,14,3,12,13,0},
            {0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15},
            {14,10,4,8,9,15,13,6,1,12,0,2,11,7,5,3}
        };
        const unsigned wordBytes = wordBits_ / 8;
        const unsigned words = wordBits_ == 32 ? 16 : 16;
        const unsigned rounds = wordBits_ == 32 ? 10 : 12;
        const std::uint64_t mask = wordBits_ == 32 ? UINT64_C(0xffffffff) : UINT64_MAX;
        std::uint64_t m[16] = {};
        for (unsigned i = 0; i < words; ++i)
            for (unsigned j = 0; j < wordBytes; ++j)
                m[i] |= std::uint64_t(block[i * wordBytes + j]) << (j * 8);
        std::uint64_t v[16];
        for (unsigned i = 0; i < 8; ++i) v[i] = state_[i];
        static const std::uint32_t iv32[8] = {
            0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
            0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
        };
        static const std::uint64_t iv64[8] = {
            UINT64_C(0x6a09e667f3bcc908), UINT64_C(0xbb67ae8584caa73b),
            UINT64_C(0x3c6ef372fe94f82b), UINT64_C(0xa54ff53a5f1d36f1),
            UINT64_C(0x510e527fade682d1), UINT64_C(0x9b05688c2b3e6c1f),
            UINT64_C(0x1f83d9abfb41bd6b), UINT64_C(0x5be0cd19137e2179)
        };
        for (unsigned i = 0; i < 8; ++i)
            v[i + 8] = wordBits_ == 32 ? iv32[i] : iv64[i];
        v[12] ^= counter_ & mask;
        if (wordBits_ == 32) v[13] ^= (counter_ >> 32) & mask;
        if (last) v[14] ^= mask;
        for (unsigned r = 0; r < rounds; ++r) {
            const std::uint8_t* s = sigma[r];
            mix(v,0,4,8,12,m[s[0]],m[s[1]]); mix(v,1,5,9,13,m[s[2]],m[s[3]]);
            mix(v,2,6,10,14,m[s[4]],m[s[5]]); mix(v,3,7,11,15,m[s[6]],m[s[7]]);
            mix(v,0,5,10,15,m[s[8]],m[s[9]]); mix(v,1,6,11,12,m[s[10]],m[s[11]]);
            mix(v,2,7,8,13,m[s[12]],m[s[13]]); mix(v,3,4,9,14,m[s[14]],m[s[15]]);
        }
        for (unsigned i = 0; i < 8; ++i) state_[i] ^= v[i] ^ v[i + 8];
    }

    unsigned wordBits_;
    unsigned digestBytes_;
    std::size_t buffered_;
    std::uint64_t counter_;
    std::array<std::uint64_t, 8> state_;
    std::array<std::uint8_t, 128> buffer_;
};

class Whirlpool {
public:
    Whirlpool() { reset(); }

    void reset()
    {
        state_.fill(0);
        buffer_.fill(0);
        totalBytes_ = 0;
        buffered_ = 0;
    }

    void update(const char* data, std::size_t size)
    {
        totalBytes_ += size;
        while (size != 0) {
            const std::size_t amount = std::min<std::size_t>(size, 64 - buffered_);
            std::memcpy(buffer_.data() + buffered_, data, amount);
            buffered_ += amount;
            data += amount;
            size -= amount;
            if (buffered_ == 64) {
                compress(buffer_.data());
                buffered_ = 0;
            }
        }
    }

    QByteArray digest() const
    {
        Whirlpool final = *this;
        const std::uint64_t bitLength = final.totalBytes_ * 8;
        final.buffer_[final.buffered_++] = 0x80;
        if (final.buffered_ > 32) {
            std::fill(final.buffer_.begin() + final.buffered_, final.buffer_.end(), 0);
            final.compress(final.buffer_.data());
            final.buffered_ = 0;
        }
        std::fill(final.buffer_.begin() + final.buffered_, final.buffer_.begin() + 56, 0);
        std::fill(final.buffer_.begin() + 56, final.buffer_.end(), 0);
        for (unsigned i = 0; i < 8; ++i)
            final.buffer_[63 - i] = std::uint8_t(bitLength >> (i * 8));
        final.compress(final.buffer_.data());
        QByteArray output;
        output.reserve(64);
        for (std::uint64_t word : final.state_)
            for (int shift = 56; shift >= 0; shift -= 8)
                output.append(char(word >> shift));
        return output;
    }

private:
    static std::uint8_t multiply(std::uint8_t value, unsigned factor)
    {
        std::uint8_t result = 0;
        while (factor != 0) {
            if (factor & 1U) result ^= value;
            const bool high = (value & 0x80U) != 0;
            value = std::uint8_t(value << 1);
            if (high) value ^= 0x1dU;
            factor >>= 1;
        }
        return result;
    }

    static std::uint64_t table(std::uint8_t value, unsigned rotation)
    {
        static const std::uint8_t sbox[256] = {
            0x18,0x23,0xc6,0xe8,0x87,0xb8,0x01,0x4f,0x36,0xa6,0xd2,0xf5,0x79,0x6f,0x91,0x52,
            0x60,0xbc,0x9b,0x8e,0xa3,0x0c,0x7b,0x35,0x1d,0xe0,0xd7,0xc2,0x2e,0x4b,0xfe,0x57,
            0x15,0x77,0x37,0xe5,0x9f,0xf0,0x4a,0xda,0x58,0xc9,0x29,0x0a,0xb1,0xa0,0x6b,0x85,
            0xbd,0x5d,0x10,0xf4,0xcb,0x3e,0x05,0x67,0xe4,0x27,0x41,0x8b,0xa7,0x7d,0x95,0xd8,
            0xfb,0xee,0x7c,0x66,0xdd,0x17,0x47,0x9e,0xca,0x2d,0xbf,0x07,0xad,0x5a,0x83,0x33,
            0x63,0x02,0xaa,0x71,0xc8,0x19,0x49,0xd9,0xf2,0xe3,0x5b,0x88,0x9a,0x26,0x32,0xb0,
            0xe9,0x0f,0xd5,0x80,0xbe,0xcd,0x34,0x48,0xff,0x7a,0x90,0x5f,0x20,0x68,0x1a,0xae,
            0xb4,0x54,0x93,0x22,0x64,0xf1,0x73,0x12,0x40,0x08,0xc3,0xec,0xdb,0xa1,0x8d,0x3d,
            0x97,0x00,0xcf,0x2b,0x76,0x82,0xd6,0x1b,0xb5,0xaf,0x6a,0x50,0x45,0xf3,0x30,0xef,
            0x3f,0x55,0xa2,0xea,0x65,0xba,0x2f,0xc0,0xde,0x1c,0xfd,0x4d,0x92,0x75,0x06,0x8a,
            0xb2,0xe6,0x0e,0x1f,0x62,0xd4,0xa8,0x96,0xf9,0xc5,0x25,0x59,0x84,0x72,0x39,0x4c,
            0x5e,0x78,0x38,0x8c,0xd1,0xa5,0xe2,0x61,0xb3,0x21,0x9c,0x1e,0x43,0xc7,0xfc,0x04,
            0x51,0x99,0x6d,0x0d,0xfa,0xdf,0x7e,0x24,0x3b,0xab,0xce,0x11,0x8f,0x4e,0xb7,0xeb,
            0x3c,0x81,0x94,0xf7,0xb9,0x13,0x2c,0xd3,0xe7,0x6e,0xc4,0x03,0x56,0x44,0x7f,0xa9,
            0x2a,0xbb,0xc1,0x53,0xdc,0x0b,0x9d,0x6c,0x31,0x74,0xf6,0x46,0xac,0x89,0x14,0xe1,
            0x16,0x3a,0x69,0x09,0x70,0xb6,0xd0,0xed,0xcc,0x42,0x98,0xa4,0x28,0x5c,0xf8,0x86
        };
        static const std::array<std::uint64_t, 2048> tables = [] {
            std::array<std::uint64_t, 2048> result = {};
            for (unsigned i = 0; i < 256; ++i) {
                const std::uint8_t s = sbox[i];
                const std::uint64_t base = (std::uint64_t(s) << 56) |
                    (std::uint64_t(s) << 48) | (std::uint64_t(multiply(s, 4)) << 40) |
                    (std::uint64_t(s) << 32) | (std::uint64_t(multiply(s, 8)) << 24) |
                    (std::uint64_t(multiply(s, 5)) << 16) |
                    (std::uint64_t(multiply(s, 2)) << 8) | multiply(s, 9);
                for (unsigned r = 0; r < 8; ++r) {
                    const unsigned shift = r * 8;
                    result[r * 256 + i] = (base >> shift) | (base << ((64 - shift) & 63U));
                }
            }
            return result;
        }();
        return tables[(rotation & 7U) * 256 + value];
    }

    static std::uint64_t load64(const std::uint8_t* bytes)
    {
        std::uint64_t value = 0;
        for (unsigned i = 0; i < 8; ++i) value = (value << 8) | bytes[i];
        return value;
    }

    void compress(const std::uint8_t* block)
    {
        static const std::uint64_t roundConstants[10] = {
            UINT64_C(0x1823c6e887b8014f), UINT64_C(0x36a6d2f5796f9152),
            UINT64_C(0x60bc9b8ea30c7b35), UINT64_C(0x1de0d7c22e4bfe57),
            UINT64_C(0x157737e59ff04ada), UINT64_C(0x58c9290ab1a06b85),
            UINT64_C(0xbd5d10f4cb3e0567), UINT64_C(0xe427418ba77d95d8),
            UINT64_C(0xfbee7c66dd17479e), UINT64_C(0xca2dbf07ad5a8333)
        };
        std::uint64_t key[8];
        std::uint64_t state[8];
        for (unsigned i = 0; i < 8; ++i) {
            key[i] = state_[i];
            state[i] = load64(block + i * 8) ^ key[i];
        }
        for (unsigned round = 0; round < 10; ++round) {
            std::uint64_t nextKey[8];
            std::uint64_t nextState[8];
            for (unsigned i = 0; i < 8; ++i) {
                nextKey[i] = 0;
                nextState[i] = 0;
                for (unsigned t = 0; t < 8; ++t) {
                    nextKey[i] ^= table(std::uint8_t(key[(i - t) & 7] >> (56 - 8 * t)), t);
                    nextState[i] ^= table(std::uint8_t(state[(i - t) & 7] >> (56 - 8 * t)), t);
                }
                if (i == 0) nextKey[i] ^= roundConstants[round];
                nextState[i] ^= nextKey[i];
            }
            std::copy(nextKey, nextKey + 8, key);
            std::copy(nextState, nextState + 8, state);
        }
        for (unsigned i = 0; i < 8; ++i) state_[i] ^= state[i] ^ load64(block + i * 8);
    }

    std::array<std::uint64_t, 8> state_;
    std::array<std::uint8_t, 64> buffer_;
    std::uint64_t totalBytes_;
    std::size_t buffered_;
};

class PeaHash {
public:
    PeaHash() : id_(0), crc32_(0xffffffffU), crc64_(UINT64_MAX),
                adlerA_(1), adlerB_(0) {}

    bool reset(int id)
    {
        id_ = id;
        hash_.reset();
        if (id == 21) {
            whirlpool_.reset();
            return true;
        }
        if (id == 17) {
            ripemd_.reset();
            return true;
        }
        if (id == 24 || id == 25) return blake2_.reset(id);
        switch (id) {
        case 0: case 1: case 2: case 3: break;
        case 16: hash_.reset(new QCryptographicHash(QCryptographicHash::Md5)); break;
        case 18: hash_.reset(new QCryptographicHash(QCryptographicHash::Sha1)); break;
        case 19: hash_.reset(new QCryptographicHash(QCryptographicHash::Sha256)); break;
        case 20: hash_.reset(new QCryptographicHash(QCryptographicHash::Sha512)); break;
        case 22: hash_.reset(new QCryptographicHash(QCryptographicHash::Sha3_256)); break;
        case 23: hash_.reset(new QCryptographicHash(QCryptographicHash::Sha3_512)); break;
        default: return false;
        }
        crc32_ = 0xffffffffU;
        crc64_ = UINT64_MAX;
        adlerA_ = 1;
        adlerB_ = 0;
        return true;
    }

    void update(const char* data, std::size_t size)
    {
        if (id_ == 24 || id_ == 25) {
            blake2_.update(data, size);
            return;
        }
        if (id_ == 17) {
            ripemd_.update(data, size);
            return;
        }
        if (id_ == 21) {
            whirlpool_.update(data, size);
            return;
        }
        if (hash_) {
            while (size) {
                const int amount = int(std::min<std::size_t>(
                    size, std::size_t(std::numeric_limits<int>::max())));
                hash_->addData(data, amount);
                data += amount;
                size -= std::size_t(amount);
            }
        } else if (id_ == 1) {
            while (size--) {
                adlerA_ = (adlerA_ + static_cast<std::uint8_t>(*data++)) % 65521U;
                adlerB_ = (adlerB_ + adlerA_) % 65521U;
            }
        } else if (id_ == 2) {
            const std::uint8_t* bytes = reinterpret_cast<const std::uint8_t*>(data);
            const auto& table = compression::crc32Table();
            while (size--)
                crc32_ = (crc32_ >> 8) ^ table[0][(crc32_ ^ *bytes++) & 0xffU];
        } else if (id_ == 3) {
            while (size--) {
                crc64_ ^= static_cast<std::uint8_t>(*data++);
                for (unsigned bit = 0; bit < 8; ++bit)
                    crc64_ = (crc64_ >> 1) ^
                        (UINT64_C(0xC96C5795D7870F42) & (UINT64_C(0) - (crc64_ & 1)));
            }
        }
    }

    QByteArray digest() const
    {
        if (id_ == 24 || id_ == 25) return blake2_.digest();
        if (id_ == 17) return ripemd_.digest();
        if (id_ == 21) return whirlpool_.digest();
        if (hash_) return hash_->result();
        QByteArray result;
        if (id_ == 1) {
            append32(&result, (adlerB_ << 16) | adlerA_);
        } else if (id_ == 2) {
            append32(&result, ~crc32_);
        } else if (id_ == 3) {
            append64(&result, ~crc64_);
        }
        return result;
    }

private:
    static void append32(QByteArray* output, std::uint32_t value)
    {
        for (unsigned i = 0; i < 4; ++i)
            output->append(char(value >> (i * 8)));
    }

    static void append64(QByteArray* output, std::uint64_t value)
    {
        for (unsigned i = 0; i < 8; ++i)
            output->append(char(value >> (i * 8)));
    }

    int id_;
    std::uint32_t crc32_;
    std::uint64_t crc64_;
    std::uint32_t adlerA_;
    std::uint32_t adlerB_;
    std::unique_ptr<QCryptographicHash> hash_;
    Blake2 blake2_;
    Ripemd160 ripemd_;
    Whirlpool whirlpool_;
};

QByteArray peaHmac(int hashId, const QByteArray& key, const QByteArray& data)
{
    const int blockSize = hashId == 20 ? 128 :
                          hashId == 23 ? 72 :
                          hashId == 22 ? 136 : 64;
    QByteArray normalized = key;
    if (normalized.size() > blockSize) {
        PeaHash hash;
        if (!hash.reset(hashId)) return QByteArray();
        hash.update(normalized.constData(), std::size_t(normalized.size()));
        normalized = hash.digest();
    }
    if (normalized.size() < blockSize)
        normalized.append(QByteArray(blockSize - normalized.size(), char(0)));
    QByteArray inner(blockSize, char(0x36));
    QByteArray outer(blockSize, char(0x5c));
    for (int i = 0; i < blockSize; ++i) {
        inner[i] = char(static_cast<std::uint8_t>(inner.at(i)) ^
                        static_cast<std::uint8_t>(normalized.at(i)));
        outer[i] = char(static_cast<std::uint8_t>(outer.at(i)) ^
                        static_cast<std::uint8_t>(normalized.at(i)));
    }
    PeaHash hash;
    if (!hash.reset(hashId)) return QByteArray();
    hash.update(inner.constData(), std::size_t(inner.size()));
    hash.update(data.constData(), std::size_t(data.size()));
    const QByteArray innerDigest = hash.digest();
    if (!hash.reset(hashId)) return QByteArray();
    hash.update(outer.constData(), std::size_t(outer.size()));
    hash.update(innerDigest.constData(), std::size_t(innerDigest.size()));
    return hash.digest();
}

std::uint32_t peaLoad32(const std::uint8_t* p)
{
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

void peaStore32(std::uint8_t* p, std::uint32_t value)
{
    p[0] = std::uint8_t(value);
    p[1] = std::uint8_t(value >> 8);
    p[2] = std::uint8_t(value >> 16);
    p[3] = std::uint8_t(value >> 24);
}

std::uint32_t peaRotateLeft(std::uint32_t value, unsigned shift)
{
    return (value << shift) | (value >> (32 - shift));
}

void peaSalsa208(std::uint8_t block[64])
{
    std::uint32_t x[16];
    std::uint32_t original[16];
    for (unsigned i = 0; i < 16; ++i) original[i] = x[i] = peaLoad32(block + i * 4);
    for (unsigned round = 0; round < 8; round += 2) {
        x[ 4] ^= peaRotateLeft(x[ 0] + x[12],  7);
        x[ 8] ^= peaRotateLeft(x[ 4] + x[ 0],  9);
        x[12] ^= peaRotateLeft(x[ 8] + x[ 4], 13);
        x[ 0] ^= peaRotateLeft(x[12] + x[ 8], 18);
        x[ 9] ^= peaRotateLeft(x[ 5] + x[ 1],  7);
        x[13] ^= peaRotateLeft(x[ 9] + x[ 5],  9);
        x[ 1] ^= peaRotateLeft(x[13] + x[ 9], 13);
        x[ 5] ^= peaRotateLeft(x[ 1] + x[13], 18);
        x[14] ^= peaRotateLeft(x[10] + x[ 6],  7);
        x[ 2] ^= peaRotateLeft(x[14] + x[10],  9);
        x[ 6] ^= peaRotateLeft(x[ 2] + x[14], 13);
        x[10] ^= peaRotateLeft(x[ 6] + x[ 2], 18);
        x[ 3] ^= peaRotateLeft(x[15] + x[11],  7);
        x[ 7] ^= peaRotateLeft(x[ 3] + x[15],  9);
        x[11] ^= peaRotateLeft(x[ 7] + x[ 3], 13);
        x[15] ^= peaRotateLeft(x[11] + x[ 7], 18);
        x[ 1] ^= peaRotateLeft(x[ 0] + x[ 3],  7);
        x[ 2] ^= peaRotateLeft(x[ 1] + x[ 0],  9);
        x[ 3] ^= peaRotateLeft(x[ 2] + x[ 1], 13);
        x[ 0] ^= peaRotateLeft(x[ 3] + x[ 2], 18);
        x[ 6] ^= peaRotateLeft(x[ 5] + x[ 4],  7);
        x[ 7] ^= peaRotateLeft(x[ 6] + x[ 5],  9);
        x[ 4] ^= peaRotateLeft(x[ 7] + x[ 6], 13);
        x[ 5] ^= peaRotateLeft(x[ 4] + x[ 7], 18);
        x[11] ^= peaRotateLeft(x[10] + x[ 9],  7);
        x[ 8] ^= peaRotateLeft(x[11] + x[10],  9);
        x[ 9] ^= peaRotateLeft(x[ 8] + x[11], 13);
        x[10] ^= peaRotateLeft(x[ 9] + x[ 8], 18);
        x[12] ^= peaRotateLeft(x[15] + x[14],  7);
        x[13] ^= peaRotateLeft(x[12] + x[15],  9);
        x[14] ^= peaRotateLeft(x[13] + x[12], 13);
        x[15] ^= peaRotateLeft(x[14] + x[13], 18);
    }
    for (unsigned i = 0; i < 16; ++i) peaStore32(block + i * 4, x[i] + original[i]);
}

void peaScryptBlockMix(std::vector<std::uint8_t>* block,
                       std::vector<std::uint8_t>* scratch, int r)
{
    const std::size_t chunk = 64;
    const std::size_t blockSize = std::size_t(128) * std::size_t(r);
    std::uint8_t x[64];
    std::memcpy(x, block->data() + blockSize - chunk, chunk);
    for (int i = 0; i < 2 * r; ++i) {
        const std::size_t offset = std::size_t(i) * chunk;
        for (std::size_t j = 0; j < chunk; ++j) x[j] ^= (*block)[offset + j];
        peaSalsa208(x);
        std::memcpy(scratch->data() + offset, x, chunk);
    }
    for (int i = 0; i < r; ++i) {
        std::memcpy(block->data() + std::size_t(i) * chunk,
                    scratch->data() + std::size_t(2 * i) * chunk, chunk);
        std::memcpy(block->data() + std::size_t(r + i) * chunk,
                    scratch->data() + std::size_t(2 * i + 1) * chunk, chunk);
    }
}

QByteArray peaPbkdf2(int hashId, const QByteArray& password, const QByteArray& salt,
                     int iterations, int outputSize);

QByteArray peaScrypt(const QByteArray& password, const QByteArray& salt,
                     std::uint32_t n, int r, int p, int outputSize)
{
    const std::size_t blockSize = std::size_t(128) * std::size_t(r);
    if (n < 2 || (n & (n - 1)) != 0 || r < 1 || p < 1 ||
        blockSize > std::numeric_limits<std::size_t>::max() / n ||
        blockSize * n > std::size_t(1024) * 1024 * 1024 ||
        blockSize > std::size_t(std::numeric_limits<int>::max()) / std::size_t(p))
        return QByteArray();
    QByteArray initial = peaPbkdf2(19, password, salt, 1, int(blockSize * p));
    if (initial.size() != int(blockSize * p)) return QByteArray();
    std::vector<std::uint8_t> v;
    std::vector<std::uint8_t> block;
    std::vector<std::uint8_t> scratch;
    try {
        v.resize(blockSize * n);
        block.resize(blockSize);
        scratch.resize(blockSize);
    } catch (const std::bad_alloc&) {
        return QByteArray();
    }
    for (int lane = 0; lane < p; ++lane) {
        for (std::size_t i = 0; i < blockSize; ++i)
            block[i] = std::uint8_t(initial.at(int(std::size_t(lane) * blockSize + i)));
        for (std::uint32_t i = 0; i < n; ++i) {
            std::memcpy(v.data() + std::size_t(i) * blockSize, block.data(), blockSize);
            peaScryptBlockMix(&block, &scratch, r);
        }
        for (std::uint32_t i = 0; i < n; ++i) {
            const std::size_t last = std::size_t(2 * r - 1) * 64;
            const std::uint64_t integer = std::uint64_t(peaLoad32(block.data() + last)) |
                (std::uint64_t(peaLoad32(block.data() + last + 4)) << 32);
            const std::size_t index = std::size_t(integer & (n - 1));
            const std::uint8_t* selected = v.data() + index * blockSize;
            for (std::size_t j = 0; j < blockSize; ++j) block[j] ^= selected[j];
            peaScryptBlockMix(&block, &scratch, r);
        }
        for (std::size_t i = 0; i < blockSize; ++i)
            initial[int(std::size_t(lane) * blockSize + i)] = char(block[i]);
    }
    return peaPbkdf2(19, password, initial, 1, outputSize);
}

QByteArray peaPbkdf2(int hashId, const QByteArray& password, const QByteArray& salt,
                     int iterations, int outputSize)
{
    QByteArray output;
    output.reserve(outputSize);
    for (std::uint32_t block = 1; output.size() < outputSize; ++block) {
        QByteArray input = salt;
        input.append(char(block >> 24));
        input.append(char(block >> 16));
        input.append(char(block >> 8));
        input.append(char(block));
        QByteArray value = peaHmac(hashId, password, input);
        if (value.isEmpty()) return QByteArray();
        QByteArray accumulator = value;
        for (int round = 1; round < iterations; ++round) {
            value = peaHmac(hashId, password, value);
            if (value.isEmpty()) return QByteArray();
            for (int i = 0; i < accumulator.size(); ++i)
                accumulator[i] = char(static_cast<std::uint8_t>(accumulator.at(i)) ^
                                      static_cast<std::uint8_t>(value.at(i)));
        }
        output.append(accumulator);
    }
    output.truncate(outputSize);
    return output;
}

bool peaAesBlock(const QByteArray& key, const std::uint8_t* input,
                 std::uint8_t* output)
{
    if ((key.size() != 16 && key.size() != 32) || !input || !output) return false;
    compression::initializeAesTables();
    alignas(16) UInt32 state[AES_NUM_IVMRK_WORDS] = {};
    std::array<std::uint8_t, AES_BLOCK_SIZE> iv = {};
    std::memcpy(output, input, AES_BLOCK_SIZE);
    Aes_SetKey_Enc(state + 4,
                   reinterpret_cast<const std::uint8_t*>(key.constData()),
                   unsigned(key.size()));
    AesCbc_Init(state, iv.data());
    if (!g_AesCbc_Encode) return false;
    g_AesCbc_Encode(state, output, 1);
    std::memset(state, 0, sizeof(state));
    return true;
}

std::uint32_t rotateLeft32(std::uint32_t value, unsigned count)
{
    return (value << count) | (value >> (32 - count));
}

void serpentSbox(unsigned box, std::uint32_t* words)
{
    static const std::uint8_t boxes[8][16] = {
        {3,8,15,1,10,6,5,11,14,13,4,2,7,0,9,12},
        {15,12,2,7,9,0,5,10,1,11,14,8,6,13,3,4},
        {8,6,7,9,3,12,10,15,13,1,14,4,0,11,5,2},
        {0,15,11,8,12,9,6,3,13,1,2,4,10,7,5,14},
        {1,15,8,3,12,0,11,6,2,5,4,10,9,14,7,13},
        {15,5,2,11,4,10,9,12,0,3,14,8,13,6,7,1},
        {7,2,12,5,8,4,6,11,14,9,1,15,13,3,10,0},
        {1,13,15,0,14,8,2,11,7,4,12,10,9,3,5,6}
    };
    std::uint32_t output[4] = {};
    for (unsigned bit = 0; bit < 32; ++bit) {
        const unsigned input = ((words[0] >> bit) & 1U) |
            (((words[1] >> bit) & 1U) << 1) |
            (((words[2] >> bit) & 1U) << 2) |
            (((words[3] >> bit) & 1U) << 3);
        const unsigned value = boxes[box & 7U][input];
        for (unsigned plane = 0; plane < 4; ++plane)
            output[plane] |= ((value >> plane) & 1U) << bit;
    }
    std::copy(output, output + 4, words);
}

class SerpentBlockCipher {
public:
    explicit SerpentBlockCipher(const QByteArray& key) : valid_(false)
    {
        if (key.size() != 16 && key.size() != 32) return;
        std::uint32_t prekeys[140] = {};
        const int words = key.size() / 4;
        for (int i = 0; i < words; ++i)
            prekeys[i] = read32(key.constData() + i * 4);
        if (words < 8) prekeys[words] = 1;
        for (unsigned i = 0; i < 132; ++i) {
            const std::uint32_t value = prekeys[i] ^ prekeys[i + 3] ^
                prekeys[i + 5] ^ prekeys[i + 7] ^ UINT32_C(0x9e3779b9) ^ i;
            prekeys[i + 8] = rotateLeft32(value, 11);
        }
        for (unsigned round = 0; round < 33; ++round) {
            for (unsigned word = 0; word < 4; ++word)
                roundKeys_[round * 4 + word] = prekeys[round * 4 + word + 8];
            serpentSbox((3U - round) & 7U, roundKeys_.data() + round * 4);
        }
        valid_ = true;
    }

    bool valid() const { return valid_; }

    void encrypt(const std::uint8_t* input, std::uint8_t* output) const
    {
        std::uint32_t state[4] = {
            read32(reinterpret_cast<const char*>(input)),
            read32(reinterpret_cast<const char*>(input + 4)),
            read32(reinterpret_cast<const char*>(input + 8)),
            read32(reinterpret_cast<const char*>(input + 12))
        };
        for (unsigned round = 0; round < 32; ++round) {
            for (unsigned word = 0; word < 4; ++word)
                state[word] ^= roundKeys_[round * 4 + word];
            serpentSbox(round & 7U, state);
            if (round == 31) break;
            state[0] = rotateLeft32(state[0], 13);
            state[2] = rotateLeft32(state[2], 3);
            state[1] ^= state[0] ^ state[2];
            state[3] ^= state[2] ^ (state[0] << 3);
            state[1] = rotateLeft32(state[1], 1);
            state[3] = rotateLeft32(state[3], 7);
            state[0] ^= state[1] ^ state[3];
            state[2] ^= state[3] ^ (state[1] << 7);
            state[0] = rotateLeft32(state[0], 5);
            state[2] = rotateLeft32(state[2], 22);
        }
        for (unsigned word = 0; word < 4; ++word) {
            state[word] ^= roundKeys_[128 + word];
            for (unsigned byteIndex = 0; byteIndex < 4; ++byteIndex)
                output[word * 4 + byteIndex] = std::uint8_t(state[word] >> (byteIndex * 8));
        }
    }

private:
    std::array<std::uint32_t, 132> roundKeys_;
    bool valid_;
};

std::uint8_t twofishQ(unsigned permutation, std::uint8_t value)
{
    static const std::uint8_t tables[2][4][16] = {
        {{8,1,7,13,6,15,3,2,0,11,5,9,14,12,10,4},
         {14,12,11,8,1,2,3,5,15,4,10,6,7,0,9,13},
         {11,10,5,14,6,13,9,0,12,8,15,3,2,4,7,1},
         {13,7,15,4,1,2,6,14,9,11,3,0,8,5,12,10}},
        {{2,8,11,13,15,7,6,14,3,1,9,4,0,10,12,5},
         {1,14,2,11,4,12,3,7,6,13,10,5,15,9,0,8},
         {4,12,7,5,1,6,9,10,0,14,13,8,2,11,3,15},
         {11,9,5,1,12,3,13,14,6,4,7,15,2,0,8,10}}
    };
    unsigned a0 = value >> 4;
    unsigned b0 = value & 15U;
    unsigned a1 = a0 ^ b0;
    unsigned b1 = a0 ^ ((b0 >> 1) | ((b0 & 1U) << 3)) ^ ((a0 << 3) & 8U);
    const unsigned a2 = tables[permutation & 1U][0][a1];
    const unsigned b2 = tables[permutation & 1U][1][b1];
    const unsigned a3 = a2 ^ b2;
    const unsigned b3 = a2 ^ ((b2 >> 1) | ((b2 & 1U) << 3)) ^ ((a2 << 3) & 8U);
    const unsigned a4 = tables[permutation & 1U][2][a3];
    const unsigned b4 = tables[permutation & 1U][3][b3];
    return std::uint8_t((b4 << 4) | a4);
}

std::uint8_t twofishMultiply(std::uint8_t a, std::uint8_t b)
{
    std::uint8_t result = 0;
    for (unsigned i = 0; i < 8; ++i) {
        if (b & 1U) result ^= a;
        const bool high = (a & 0x80U) != 0;
        a = std::uint8_t(a << 1);
        if (high) a ^= 0x69U;
        b = std::uint8_t(b >> 1);
    }
    return result;
}

std::uint32_t twofishMds(unsigned column, std::uint8_t value)
{
    static const std::uint8_t coefficients[4][4] = {
        {0x01,0x5b,0xef,0xef}, {0xef,0xef,0x5b,0x01},
        {0x5b,0xef,0x01,0xef}, {0x5b,0x01,0xef,0x5b}
    };
    const std::uint8_t substituted = twofishQ(column == 0 || column == 2 ? 1 : 0, value);
    std::uint32_t result = 0;
    for (unsigned row = 0; row < 4; ++row)
        result |= std::uint32_t(twofishMultiply(substituted, coefficients[column][row])) << (8 * row);
    return result;
}

std::uint32_t twofishRsMultiply(std::uint32_t a, std::uint32_t b)
{
    for (unsigned i = 0; i < 8; ++i) {
        const std::uint32_t c = b >> 24;
        const std::uint32_t c2 = (c & 0x80U) ? ((c << 1) ^ 0x14dU) : (c << 1);
        const std::uint32_t c1 = c2 ^ (c >> 1) ^ ((c & 1U) ? 0xa6U : 0);
        const std::uint32_t rs = c | (c1 << 8) | (c2 << 16) | (c1 << 24);
        b = rs ^ (b << 8) ^ (a >> 24);
        a <<= 8;
    }
    return b;
}

class TwofishBlockCipher {
public:
    explicit TwofishBlockCipher(const QByteArray& key) : valid_(false)
    {
        if (key.size() != 16 && key.size() != 32) return;
        std::array<std::uint8_t, 32> bytes = {};
        std::memcpy(bytes.data(), key.constData(), std::size_t(key.size()));
        const unsigned keyBytes = unsigned(key.size());
        const unsigned keyWords = keyBytes / 8;
        std::array<std::uint8_t, 16> s = {};
        for (unsigned i = 0; i < keyWords; ++i) {
            const std::uint32_t a = read32(reinterpret_cast<const char*>(bytes.data() + i * 8));
            const std::uint32_t b = read32(reinterpret_cast<const char*>(bytes.data() + i * 8 + 4));
            const std::uint32_t word = twofishRsMultiply(a, b);
            for (unsigned j = 0; j < 4; ++j) s[i * 4 + j] = std::uint8_t(word >> (j * 8));
        }

        for (unsigned i = 0; i < 40; i += 2) {
            const std::uint8_t j = std::uint8_t(i);
            const std::uint8_t n = std::uint8_t(i + 1);
            std::uint8_t x[4], y[4];
            if (keyBytes == 16) {
                for (unsigned k = 0; k < 4; ++k) {
                    x[k] = std::uint8_t(twofishQ(k & 1U, j) ^ bytes[8 + k]);
                    y[k] = std::uint8_t(twofishQ(k & 1U, n) ^ bytes[12 + k]);
                }
            } else {
                x[0] = twofishQ(0, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(1,j) ^ bytes[24])) ^ bytes[16])) ^ bytes[8];
                x[1] = twofishQ(1, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(0,j) ^ bytes[25])) ^ bytes[17])) ^ bytes[9];
                x[2] = twofishQ(0, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(0,j) ^ bytes[26])) ^ bytes[18])) ^ bytes[10];
                x[3] = twofishQ(1, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(1,j) ^ bytes[27])) ^ bytes[19])) ^ bytes[11];
                y[0] = twofishQ(0, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(1,n) ^ bytes[28])) ^ bytes[20])) ^ bytes[12];
                y[1] = twofishQ(1, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(0,n) ^ bytes[29])) ^ bytes[21])) ^ bytes[13];
                y[2] = twofishQ(0, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(0,n) ^ bytes[30])) ^ bytes[22])) ^ bytes[14];
                y[3] = twofishQ(1, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(1,n) ^ bytes[31])) ^ bytes[23])) ^ bytes[15];
            }
            std::uint32_t a = twofishMds(0, std::uint8_t(twofishQ(0,x[0]) ^ bytes[0])) ^
                              twofishMds(1, std::uint8_t(twofishQ(0,x[1]) ^ bytes[1])) ^
                              twofishMds(2, std::uint8_t(twofishQ(1,x[2]) ^ bytes[2])) ^
                              twofishMds(3, std::uint8_t(twofishQ(1,x[3]) ^ bytes[3]));
            std::uint32_t b = twofishMds(0, std::uint8_t(twofishQ(0,y[0]) ^ bytes[4])) ^
                              twofishMds(1, std::uint8_t(twofishQ(0,y[1]) ^ bytes[5])) ^
                              twofishMds(2, std::uint8_t(twofishQ(1,y[2]) ^ bytes[6])) ^
                              twofishMds(3, std::uint8_t(twofishQ(1,y[3]) ^ bytes[7]));
            b = rotateLeft32(b, 8);
            a += b;
            b += a;
            roundKeys_[i] = a;
            roundKeys_[i + 1] = rotateLeft32(b, 9);
        }

        for (unsigned i = 0; i < 256; ++i) {
            if (keyBytes == 16) {
                sboxes_[0][i] = twofishMds(0, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(0,i) ^ s[0])) ^ s[4]));
                sboxes_[1][i] = twofishMds(1, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(1,i) ^ s[1])) ^ s[5]));
                sboxes_[2][i] = twofishMds(2, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(0,i) ^ s[2])) ^ s[6]));
                sboxes_[3][i] = twofishMds(3, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(1,i) ^ s[3])) ^ s[7]));
            } else {
                sboxes_[0][i] = twofishMds(0, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(1,i) ^ s[0])) ^ s[4])) ^ s[8])) ^ s[12]));
                sboxes_[1][i] = twofishMds(1, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(0,i) ^ s[1])) ^ s[5])) ^ s[9])) ^ s[13]));
                sboxes_[2][i] = twofishMds(2, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(0,i) ^ s[2])) ^ s[6])) ^ s[10])) ^ s[14]));
                sboxes_[3][i] = twofishMds(3, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(1, std::uint8_t(twofishQ(0, std::uint8_t(twofishQ(1,i) ^ s[3])) ^ s[7])) ^ s[11])) ^ s[15]));
            }
        }
        valid_ = true;
    }

    bool valid() const { return valid_; }

    void encrypt(const std::uint8_t* input, std::uint8_t* output) const
    {
        std::uint32_t a = read32(reinterpret_cast<const char*>(input)) ^ roundKeys_[0];
        std::uint32_t b = read32(reinterpret_cast<const char*>(input + 4)) ^ roundKeys_[1];
        std::uint32_t c = read32(reinterpret_cast<const char*>(input + 8)) ^ roundKeys_[2];
        std::uint32_t d = read32(reinterpret_cast<const char*>(input + 12)) ^ roundKeys_[3];
        for (unsigned round = 0; round < 8; ++round) {
            std::uint32_t x = sboxes_[0][a & 0xffU] ^ sboxes_[1][(a >> 8) & 0xffU] ^
                sboxes_[2][(a >> 16) & 0xffU] ^ sboxes_[3][a >> 24];
            std::uint32_t y = sboxes_[0][b >> 24] ^ sboxes_[1][b & 0xffU] ^
                sboxes_[2][(b >> 8) & 0xffU] ^ sboxes_[3][(b >> 16) & 0xffU];
            c = (c ^ (x + y + roundKeys_[8 + round * 4])) >> 1 |
                ((c ^ (x + y + roundKeys_[8 + round * 4])) << 31);
            d = rotateLeft32(d, 1) ^ (x + y + y + roundKeys_[9 + round * 4]);

            x = sboxes_[0][c & 0xffU] ^ sboxes_[1][(c >> 8) & 0xffU] ^
                sboxes_[2][(c >> 16) & 0xffU] ^ sboxes_[3][c >> 24];
            y = sboxes_[0][d >> 24] ^ sboxes_[1][d & 0xffU] ^
                sboxes_[2][(d >> 8) & 0xffU] ^ sboxes_[3][(d >> 16) & 0xffU];
            a = (a ^ (x + y + roundKeys_[10 + round * 4])) >> 1 |
                ((a ^ (x + y + roundKeys_[10 + round * 4])) << 31);
            b = rotateLeft32(b, 1) ^ (x + y + y + roundKeys_[11 + round * 4]);
        }
        const std::uint32_t result[4] = {
            c ^ roundKeys_[4], d ^ roundKeys_[5], a ^ roundKeys_[6], b ^ roundKeys_[7]
        };
        for (unsigned word = 0; word < 4; ++word)
            for (unsigned byteIndex = 0; byteIndex < 4; ++byteIndex)
                output[word * 4 + byteIndex] = std::uint8_t(result[word] >> (byteIndex * 8));
    }

private:
    std::array<std::uint32_t, 40> roundKeys_;
    std::array<std::array<std::uint32_t, 256>, 4> sboxes_;
    bool valid_;
};

class AesBlockCipher {
public:
    explicit AesBlockCipher(const QByteArray& key) : key_(key) {}
    bool valid() const { return key_.size() == 16 || key_.size() == 32; }
    void encrypt(const std::uint8_t* input, std::uint8_t* output) const
    {
        peaAesBlock(key_, input, output);
    }

private:
    QByteArray key_;
};

void peaDoubleBlock(std::array<std::uint8_t, 16>* block)
{
    std::uint8_t carry = 0;
    for (int i = 15; i >= 0; --i) {
        const std::uint8_t next = std::uint8_t((*block)[i] >> 7);
        (*block)[i] = std::uint8_t(((*block)[i] << 1) | carry);
        carry = next;
    }
    if (carry) (*block)[15] ^= 0x87;
}

template <typename Cipher>
QByteArray peaCmac(const Cipher& cipher, std::uint8_t domain,
                   const QByteArray& message)
{
    std::array<std::uint8_t, 16> zero = {};
    std::array<std::uint8_t, 16> l = {};
    cipher.encrypt(zero.data(), l.data());
    std::array<std::uint8_t, 16> k1 = l;
    peaDoubleBlock(&k1);
    std::array<std::uint8_t, 16> k2 = k1;
    peaDoubleBlock(&k2);

    QByteArray input(16, char(0));
    input[15] = char(domain);
    input.append(message);
    const int inputSize = static_cast<int>(input.size());
    const int blocks = std::max(1, (inputSize + 15) / 16);
    const bool complete = inputSize % 16 == 0;
    std::array<std::uint8_t, 16> state = {};
    std::array<std::uint8_t, 16> block = {};
    for (int index = 0; index < blocks - 1; ++index) {
        for (int i = 0; i < 16; ++i)
            block[i] = std::uint8_t(state[i] ^
                static_cast<std::uint8_t>(input.at(index * 16 + i)));
        cipher.encrypt(block.data(), state.data());
    }
    const int offset = (blocks - 1) * 16;
    const int tail = inputSize - offset;
    block.fill(0);
    for (int i = 0; i < tail; ++i)
        block[i] = static_cast<std::uint8_t>(input.at(offset + i));
    if (complete) {
        for (int i = 0; i < 16; ++i) block[i] ^= k1[i];
    } else {
        block[tail] = 0x80;
        for (int i = 0; i < 16; ++i) block[i] ^= k2[i];
    }
    for (int i = 0; i < 16; ++i) block[i] ^= state[i];
    std::array<std::uint8_t, 16> result = {};
    cipher.encrypt(block.data(), result.data());
    return QByteArray(reinterpret_cast<const char*>(result.data()), 16);
}

void peaIncrementCounter(std::array<std::uint8_t, 16>* counter)
{
    for (int i = 15; i >= 0; --i)
        if (++(*counter)[i] != 0) break;
}

template <typename Cipher>
bool peaEaxDecrypt(const Cipher& cipher, const QByteArray& nonce,
                   const QByteArray& ciphertext, const QByteArray& expectedTag,
                   QByteArray* plaintext, QByteArray* computedTag = nullptr)
{
    const QByteArray nonceTag = peaCmac(cipher, 0, nonce);
    const QByteArray headerTag = peaCmac(cipher, 1, QByteArray());
    const QByteArray messageTag = peaCmac(cipher, 2, ciphertext);
    if (nonceTag.size() != 16 || headerTag.size() != 16 || messageTag.size() != 16)
        return false;
    QByteArray tag(16, char(0));
    for (int i = 0; i < 16; ++i)
        tag[i] = char(static_cast<std::uint8_t>(nonceTag.at(i)) ^
                      static_cast<std::uint8_t>(headerTag.at(i)) ^
                      static_cast<std::uint8_t>(messageTag.at(i)));
    if (computedTag) *computedTag = tag;
    if (!expectedTag.isEmpty() && (expectedTag.size() != 16 || tag != expectedTag))
        return false;

    std::array<std::uint8_t, 16> counter = {};
    std::memcpy(counter.data(), nonceTag.constData(), 16);
    QByteArray decoded = ciphertext;
    std::array<std::uint8_t, 16> keyStream = {};
    const int decodedSize = static_cast<int>(decoded.size());
    for (int offset = 0; offset < decodedSize; offset += 16) {
        cipher.encrypt(counter.data(), keyStream.data());
        const int amount = std::min(16, decodedSize - offset);
        for (int i = 0; i < amount; ++i)
            decoded[offset + i] = char(static_cast<std::uint8_t>(decoded.at(offset + i)) ^
                                       keyStream[std::size_t(i)]);
        peaIncrementCounter(&counter);
    }
    *plaintext = decoded;
    return true;
}

bool peaCtrDecrypt(const QByteArray& key, const QByteArray& ciphertext,
                   QByteArray* plaintext)
{
    if (key.size() != 16) return false;
    std::array<std::uint8_t, 16> counter = {};
    std::array<std::uint8_t, 16> keyStream = {};
    QByteArray decoded = ciphertext;
    const int decodedSize = static_cast<int>(decoded.size());
    for (int offset = 0; offset < decodedSize; offset += 16) {
        if (!peaAesBlock(key, counter.data(), keyStream.data())) return false;
        const int amount = std::min(16, decodedSize - offset);
        for (int i = 0; i < amount; ++i)
            decoded[offset + i] = char(static_cast<std::uint8_t>(decoded.at(offset + i)) ^
                                       keyStream[std::size_t(i)]);
        peaIncrementCounter(&counter);
    }
    *plaintext = decoded;
    return true;
}

bool peaEaxDecryptCipher(char cipherId, const QByteArray& key, const QByteArray& nonce,
                         const QByteArray& ciphertext, const QByteArray& expectedTag,
                         QByteArray* plaintext, QByteArray* computedTag)
{
    if (cipherId == 'A') {
        const AesBlockCipher cipher(key);
        return cipher.valid() && peaEaxDecrypt(cipher, nonce, ciphertext, expectedTag,
                                                plaintext, computedTag);
    }
    if (cipherId == 'T') {
        const TwofishBlockCipher cipher(key);
        return cipher.valid() && peaEaxDecrypt(cipher, nonce, ciphertext, expectedTag,
                                                plaintext, computedTag);
    }
    if (cipherId == 'S') {
        const SerpentBlockCipher cipher(key);
        return cipher.valid() && peaEaxDecrypt(cipher, nonce, ciphertext, expectedTag,
                                                plaintext, computedTag);
    }
    return false;
}

QByteArray peaDeriveTripleKey(char cipherId, bool scrypt, bool hybrid, int level,
                              const QByteArray& password, const QByteArray& salt)
{
    static const std::uint32_t memoryN[8] = {
        65536U, 131072U, 262144U, 524288U, 1048576U, 1048576U, 1048576U, 1048576U
    };
    static const int parallelism[8] = { 1, 1, 1, 1, 1, 2, 4, 8 };
    if (level < 0 || level > 7) return QByteArray();
    const int iterations = (level * 100000) +
        (cipherId == 'A' ? 25000 : cipherId == 'T' ? 50000 : 75000);
    if (scrypt || (hybrid && cipherId != 'S')) {
        std::uint32_t n = memoryN[level];
        int r = 8;
        if (hybrid && cipherId == 'T') {
            n /= 2;
            r = 16;
        }
        return peaScrypt(password, salt, n, r, parallelism[level], 66);
    }
    int hashId = cipherId == 'A' ? 21 : cipherId == 'T' ? 20 : 23;
    int rounds = iterations;
    if (hybrid && cipherId == 'S') {
        static const int hybridIterations[8] = {
            75000, 275000, 575000, 1075000, 2075000, 5075000, 10075000, 25075000
        };
        rounds = hybridIterations[level];
    }
    return peaPbkdf2(hashId, password, salt, rounds, 66);
}

bool decryptPeaStream(QByteArray* archive, const QString& password,
                      QString* error, ModuleOpenError* openError)
{
    if (!archive || archive->size() < 36) return false;
    const int algorithm = static_cast<std::uint8_t>(archive->at(18));
    const bool triple = algorithm >= 0x44 && algorithm <= 0x4c;
    const bool hmac = algorithm == 0x30;
    const bool eax128 = algorithm == 0x31;
    const bool twofish128 = algorithm == 0x32;
    const bool serpent128 = algorithm == 0x33;
    const bool eax256 = algorithm == 0x41 || algorithm == 0x42 || algorithm == 0x43;
    const bool twofish256 = algorithm == 0x42;
    const bool serpent256 = algorithm == 0x43;
    if (!hmac && !eax128 && !eax256 && !twofish128 && !serpent128 && !triple) {
        if (error) *error = QStringLiteral("Unsupported PEA encryption algorithm %1")
            .arg(algorithm);
        return false;
    }
    if (password.isEmpty()) {
        if (openError) *openError = ModuleOpenError::PasswordRequired;
        if (error) *error = QStringLiteral("A password is required for this PEA archive");
        return false;
    }
    const int compression = static_cast<std::uint8_t>(archive->at(16));
    const int cryptoHeaderSize = triple ? 68 : 36;
    const int headerSize = triple ? cryptoHeaderSize :
        cryptoHeaderSize + (compression == 0 ? 0 : 4);
    const int tagSize = triple ? 48 : 16;
    if (archive->size() < headerSize + tagSize) {
        if (error) *error = QStringLiteral("Invalid PEA encryption header");
        return false;
    }
    QByteArray derivationInput = password.toUtf8();
    derivationInput.append(archive->constData(), 22);
    if (triple) {
        for (int i = 0; i < 3; ++i) {
            if (static_cast<std::uint8_t>(archive->at(20 + i * 16)) != 0 ||
                static_cast<std::uint8_t>(archive->at(21 + i * 16)) != 0) {
                if (error) *error = QStringLiteral("Invalid PEA cascade subheader");
                return false;
            }
        }
    } else if (static_cast<std::uint8_t>(archive->at(20)) != 0 ||
               static_cast<std::uint8_t>(archive->at(21)) != 0) {
        if (error) *error = QStringLiteral("Invalid PEA encryption header");
        return false;
    }
    const QByteArray salt = archive->mid(22, 12);
    const int hashId = eax256 ? 21 : 18;
    const int keySize = eax256 ? 32 : 16;
    QByteArray material;
    QString chain;
    bool useScrypt = false;
    bool useHybrid = false;
    int level = 0;
    if (triple) {
        static const char* const permutations[3] = { "ATS", "TSA", "SAT" };
        const int scheme = (algorithm - 0x44) / 3;
        const int order = (algorithm - 0x44) % 3;
        chain = QString::fromLatin1(permutations[order]);
        useScrypt = scheme == 1;
        useHybrid = scheme == 2;
        level = static_cast<std::uint8_t>(archive->at(9));
        if (level > 7) {
            if (error) *error = QStringLiteral("Unsupported PEA key derivation level");
            return false;
        }
        QVector<QByteArray> materials;
        for (int i = 0; i < 3; ++i) {
            QByteArray layerPassword = derivationInput;
            if (i > 0) {
                const int saltChar = i == 1 ? 1 : 2;
                const std::uint8_t marker = std::uint8_t(chain.at(saltChar).toLatin1());
                for (int j = 0; j < layerPassword.size(); ++j) {
                    const std::uint8_t transform = i == 1 ?
                        std::uint8_t(layerPassword.size() + j) :
                        std::uint8_t(layerPassword.size() ^ j);
                    layerPassword[j] = char(static_cast<std::uint8_t>(layerPassword.at(j)) ^
                                            transform ^ marker);
                }
            }
            const int headerOffset = 20 + i * 16;
            const QByteArray layerSalt = archive->mid(headerOffset + 2, 12);
            const char cipherId = chain.at(i).toLatin1();
            const QByteArray layerMaterial = peaDeriveTripleKey(
                cipherId, useScrypt, useHybrid, level, layerPassword, layerSalt);
            if (layerMaterial.size() != 66) {
                if (error) *error = QStringLiteral("PEA password key derivation failed");
                return false;
            }
            materials.push_back(layerMaterial);
        }
        const std::uint16_t verifier = read16(materials[0].constData() + 64) ^
            read16(materials[1].constData() + 64) ^
            read16(materials[2].constData() + 64);
        if (verifier != read16(archive->constData() + 66)) {
            if (openError) *openError = ModuleOpenError::PasswordInvalidOrCorrupt;
            if (error) *error = QStringLiteral("The PEA password is incorrect");
            return false;
        }
        QByteArray ciphertext = archive->mid(headerSize,
            archive->size() - headerSize - tagSize);
        QByteArray actualTags(48, char(0));
        for (int i = 2; i >= 0; --i) {
            QByteArray plaintext;
            QByteArray layerTag;
            if (!peaEaxDecryptCipher(chain.at(i).toLatin1(), materials[i].left(32),
                    materials[i].mid(32, 32), ciphertext, QByteArray(),
                    &plaintext, &layerTag)) {
                if (openError) *openError = ModuleOpenError::PasswordInvalidOrCorrupt;
                if (error) *error = QStringLiteral("PEA cascade decryption failed");
                return false;
            }
            actualTags.replace(i * 16, 16, layerTag);
            ciphertext.swap(plaintext);
        }
        const QByteArray aggregate = QCryptographicHash::hash(
            actualTags, QCryptographicHash::Sha3_384);
        if (aggregate != archive->right(tagSize)) {
            if (openError) *openError = ModuleOpenError::PasswordInvalidOrCorrupt;
            if (error) *error = QStringLiteral("PEA stream authentication failed");
            return false;
        }
        if (ciphertext.isEmpty()) return false;
        const int maskedBytes = 1 + static_cast<std::uint8_t>(ciphertext.at(0));
        if (maskedBytes > ciphertext.size()) {
            if (error) *error = QStringLiteral("Invalid PEA cascade size mask");
            return false;
        }
        QByteArray clear = archive->left(20);
        clear.append(ciphertext.mid(maskedBytes));
        *archive = clear;
        return true;
    }
    material = peaPbkdf2(hashId, derivationInput, salt, 1000, keySize * 2 + 2);
    if (material.size() != keySize * 2 + 2) {
        if (error) *error = QStringLiteral("PEA password key derivation failed");
        return false;
    }
    const std::uint16_t verifier = read16(material.constData() + keySize * 2);
    if (verifier != read16(archive->constData() + 34)) {
        if (openError) *openError = ModuleOpenError::PasswordInvalidOrCorrupt;
        if (error) *error = QStringLiteral("The PEA password is incorrect");
        return false;
    }
    const QByteArray key = material.left(keySize);
    const QByteArray ciphertext = archive->mid(headerSize,
        archive->size() - headerSize - tagSize);
    const QByteArray tag = archive->right(tagSize);
    QByteArray plaintext;
    bool authenticated = false;
    if (hmac) {
        const QByteArray expected = peaHmac(18, material.mid(keySize, keySize), ciphertext)
            .left(tagSize);
        authenticated = expected.size() == tagSize && expected == tag &&
                        peaCtrDecrypt(key, ciphertext, &plaintext);
    } else if (serpent128 || serpent256) {
        const SerpentBlockCipher cipher(key);
        authenticated = cipher.valid() && peaEaxDecrypt(
            cipher, material.mid(keySize, keySize), ciphertext, tag, &plaintext);
    } else if (twofish128 || twofish256) {
        const TwofishBlockCipher cipher(key);
        authenticated = cipher.valid() && peaEaxDecrypt(
            cipher, material.mid(keySize, keySize), ciphertext, tag, &plaintext);
    } else {
        const AesBlockCipher cipher(key);
        authenticated = cipher.valid() && peaEaxDecrypt(
            cipher, material.mid(keySize, keySize), ciphertext, tag, &plaintext);
    }
    if (!authenticated) {
        if (openError) *openError = ModuleOpenError::PasswordInvalidOrCorrupt;
        if (error) *error = QStringLiteral("PEA stream authentication failed");
        return false;
    }

    QByteArray clear = archive->left(20);
    if (compression != 0) clear.append(archive->mid(cryptoHeaderSize, 4));
    clear[18] = char(0);
    clear.append(plaintext);
    *archive = clear;
    return true;
}

QStringList safePath(QString name)
{
    name.replace(QLatin1Char('\\'), QLatin1Char('/'));
    while (name.startsWith(QLatin1Char('/'))) name.remove(0, 1);
    if (name.size() >= 2 && name.at(1) == QLatin1Char(':')) name.remove(0, 2);
    while (name.startsWith(QLatin1Char('/'))) name.remove(0, 1);
    while (name.endsWith(QLatin1Char('/'))) name.chop(1);
    QStringList parts;
    const QString forbidden = QStringLiteral("<>:\"|?*");
    const QStringList source = name.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (QString part : source) {
        if (part == QStringLiteral(".") || part == QStringLiteral("..")) return {};
        for (QChar& c : part)
            if (c.unicode() < 0x20 || forbidden.contains(c)) c = QLatin1Char('_');
        if (!part.isEmpty()) parts.push_back(part);
    }
    return parts;
}

bool decodeName(const QByteArray& bytes, int encoding, QString* value)
{
    if (encoding != 1) return false;
    const QString decoded = QString::fromLocal8Bit(bytes.constData(), bytes.size());
    if (decoded.toLocal8Bit() != bytes) return false;
    *value = decoded;
    return true;
}

bool collectVolumes(const QString& path, QVector<QByteArray>* volumes, QString* error)
{
    const QRegularExpression splitName(QStringLiteral("^(.*)\\.(\\d{6})\\.pea$"),
                                       QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = splitName.match(path);
    QString first = path;
    if (match.hasMatch()) {
        if (match.captured(2) != QStringLiteral("000001")) {
            if (error) *error = QStringLiteral("Open the first PEA volume (.000001.pea)");
            return false;
        }
        first = match.captured(1) + QStringLiteral(".000001.pea");
    }
    for (unsigned index = 1; index <= 1024; ++index) {
        QString current = first;
        if (match.hasMatch())
            current = match.captured(1) + QStringLiteral(".%1.pea")
                .arg(index, 6, 10, QLatin1Char('0'));
        else if (index > 1)
            break;
        QFile file(current);
        if (!file.open(QIODevice::ReadOnly)) {
            if (index == 1) {
                if (error) *error = QStringLiteral("Could not read PEA archive: %1")
                    .arg(file.errorString());
                return false;
            }
            if (match.hasMatch() && index == 2) {
                if (error) *error = QStringLiteral("The first PEA volume has no continuation");
                return false;
            }
            break;
        }
        if (file.size() < 0 || std::uint64_t(file.size()) > kMaxArchiveSize) {
            if (error) *error = QStringLiteral("PEA volume exceeds the supported size limit");
            return false;
        }
        const QByteArray bytes = file.readAll();
        if (bytes.size() != file.size()) {
            if (error) *error = QStringLiteral("Could not read the complete PEA volume");
            return false;
        }
        volumes->push_back(bytes);
        if (!match.hasMatch()) break;
    }
    if (volumes->isEmpty()) {
        if (error) *error = QStringLiteral("PEA archive has no volumes");
        return false;
    }
    return true;
}

bool validateVolumes(const QVector<QByteArray>& volumes, int algorithm,
                     QByteArray* logical, QString* error)
{
    const int tagSize = digestSize(algorithm);
    if (tagSize < 0) {
        if (error) *error = QStringLiteral("Unsupported PEA volume checksum algorithm %1")
            .arg(algorithm);
        return false;
    }
    if (std::size_t(logical->size()) > kMaxArchiveSize) return false;
    for (int i = 0; i < volumes.size(); ++i) {
        const QByteArray& volume = volumes.at(i);
        if (volume.size() < 10 + tagSize) {
            if (error) *error = QStringLiteral("Truncated PEA volume");
            return false;
        }
        const int contentSize = volume.size() - tagSize;
        if (algorithm != 0) {
            PeaHash hash;
            if (!hash.reset(algorithm)) {
                if (error) *error = QStringLiteral("Unsupported PEA volume checksum algorithm %1")
                    .arg(algorithm);
                return false;
            }
            hash.update(volume.constData(), std::size_t(contentSize));
            if (hash.digest() != volume.mid(contentSize, tagSize)) {
                if (error) *error = QStringLiteral("PEA volume checksum mismatch");
                return false;
            }
        }
        if (std::size_t(logical->size()) + std::size_t(contentSize) > kMaxArchiveSize) {
            if (error) *error = QStringLiteral("PEA archive exceeds the supported size limit");
            return false;
        }
        logical->append(volume.constData(), contentSize);
    }
    return true;
}

bool readBytes(const QByteArray& input, std::size_t* position, std::size_t count,
               const char** bytes)
{
    if (!position || !bytes || *position > std::size_t(input.size()) ||
        count > std::size_t(input.size()) - *position) return false;
    *bytes = input.constData() + *position;
    *position += count;
    return true;
}

bool appendObjectTag(const QByteArray& archive, std::size_t* position,
                     PeaHash* hash, int algorithm, QString* error)
{
    const int size = digestSize(algorithm);
    if (size < 0) {
        if (error) *error = QStringLiteral("Unsupported PEA object checksum algorithm %1")
            .arg(algorithm);
        return false;
    }
    if (size == 0) return true;
    if (*position > std::size_t(archive.size()) ||
        std::size_t(size) > std::size_t(archive.size()) - *position) {
        if (error) *error = QStringLiteral("Truncated PEA object checksum");
        return false;
    }
    const QByteArray expected = archive.mid(int(*position), size);
    *position += std::size_t(size);
    if (hash->digest() != expected) {
        if (error) *error = QStringLiteral("PEA object checksum mismatch");
        return false;
    }
    return true;
}

bool parseArchive(QByteArray archive, const QString& logicalName,
                  const QString& password,
                  QVector<ResourceEntry>* resources, QString* error,
                  ModuleOpenError* openError)
{
    if (archive.size() < 20 || static_cast<std::uint8_t>(archive.at(0)) != 0xea) {
        if (error) *error = QStringLiteral("Invalid or truncated PEA header");
        return false;
    }
    const int version = static_cast<std::uint8_t>(archive.at(1));
    const int revision = static_cast<std::uint8_t>(archive.at(2));
    if (version != 1 || revision > 6) {
        if (error) *error = QStringLiteral("Unsupported PEA archive version %1.%2")
            .arg(version).arg(revision);
        return false;
    }
    const int volumeAlgorithm = static_cast<std::uint8_t>(archive.at(3));
    const int volumeSize = digestSize(volumeAlgorithm);
    if (volumeSize < 0) {
        if (error) *error = QStringLiteral("Unsupported PEA volume checksum algorithm %1")
            .arg(volumeAlgorithm);
        return false;
    }
    if (static_cast<std::uint8_t>(archive.at(4)) != 0) {
        if (error) *error = QStringLiteral("Unsupported PEA archive ECC method");
        return false;
    }
    if (archive.mid(10, 6) != QByteArray("\0\0POD\0", 6)) {
        if (error) *error = QStringLiteral("Invalid PEA stream signature");
        return false;
    }
    const int compression = static_cast<std::uint8_t>(archive.at(16));
    int streamAlgorithm = static_cast<std::uint8_t>(archive.at(18));
    const int objectAlgorithm = static_cast<std::uint8_t>(archive.at(19));
    if (compression > 3) {
        if (error) *error = QStringLiteral("Unsupported PEA compression method %1")
            .arg(compression);
        return false;
    }
    const bool encrypted = streamAlgorithm == 0x30 || streamAlgorithm == 0x31 ||
                          streamAlgorithm == 0x32 || streamAlgorithm == 0x33 ||
                          (streamAlgorithm >= 0x41 && streamAlgorithm <= 0x4c);
    if (encrypted) {
        if (!decryptPeaStream(&archive, password, error, openError)) return false;
        streamAlgorithm = 0;
    }
    const int streamSize = digestSize(streamAlgorithm);
    const int objectSize = digestSize(objectAlgorithm);
    if (streamSize < 0 || objectSize < 0) {
        if (error) *error = QStringLiteral("Unsupported PEA authentication algorithm");
        return false;
    }
    if (static_cast<std::uint8_t>(archive.at(17)) != 0) {
        if (error) *error = QStringLiteral("Unsupported PEA stream ECC method");
        return false;
    }

    std::size_t position = 20;
    std::uint32_t blockSize = 0;
    if (compression != 0) {
        const char* field = nullptr;
        if (!readBytes(archive, &position, 4, &field)) {
            if (error) *error = QStringLiteral("Truncated PEA compression header");
            return false;
        }
        blockSize = read32(field);
        if (blockSize == 0 || blockSize > kMaxBlockSize) {
            if (error) *error = QStringLiteral("Invalid PEA compression block size");
            return false;
        }
    }

    QVector<ResourceEntry> parsed;
    std::size_t entryCount = 0;
    bool ended = false;
    while (position < std::size_t(archive.size())) {
        if (++entryCount > kMaxEntries) {
            if (error) *error = QStringLiteral("PEA archive contains too many objects");
            return false;
        }
        const std::size_t objectStart = position;
        const char* field = nullptr;
        if (!readBytes(archive, &position, 2, &field)) break;
        const std::uint16_t nameSize = read16(field);
        PeaHash objectHash;
        if (!objectHash.reset(objectAlgorithm)) {
            if (error) *error = QStringLiteral("Unsupported PEA object checksum algorithm %1")
                .arg(objectAlgorithm);
            return false;
        }
        objectHash.update(archive.constData() + objectStart, 2);
        if (nameSize == 0) {
            const char* trigger = nullptr;
            if (!readBytes(archive, &position, 4, &trigger) ||
                std::memcmp(trigger, "EOA\0", 4) != 0) {
                if (error) *error = QStringLiteral("Invalid PEA stream trigger");
                return false;
            }
            ended = true;
            break;
        }
        if (nameSize > 32768 || !readBytes(archive, &position, nameSize, &field)) {
            if (error) *error = QStringLiteral("Invalid or truncated PEA object name");
            return false;
        }
        QByteArray encodedName(field, nameSize);
        objectHash.update(field, nameSize);
        QString objectName;
        if (!decodeName(encodedName, static_cast<std::uint8_t>(archive.at(7)), &objectName)) {
            if (error) *error = QStringLiteral("Unsupported or invalid PEA object name encoding");
            return false;
        }
        if (!readBytes(archive, &position, 8, &field)) {
            if (error) *error = QStringLiteral("Truncated PEA object metadata");
            return false;
        }
        objectHash.update(field, 8);
        const std::uint32_t attributes = read32(field + 4);
        const bool directory = (attributes & 0x10U) != 0 ||
                               objectName.endsWith(QLatin1Char('/')) ||
                               objectName.endsWith(QLatin1Char('\\'));
        std::uint64_t fileSize = 0;
        QByteArray content;
        if (!directory) {
            if (!readBytes(archive, &position, 8, &field)) {
                if (error) *error = QStringLiteral("Truncated PEA object size");
                return false;
            }
            objectHash.update(field, 8);
            fileSize = read64(field);
            if (fileSize > std::uint64_t(std::numeric_limits<int>::max())) {
                if (error) *error = QStringLiteral("PEA object exceeds the supported size limit");
                return false;
            }
            content.reserve(int(fileSize));
            std::uint64_t remaining = fileSize;
            if (compression == 0) {
                if (remaining > std::uint64_t(archive.size()) - position) {
                    if (error) *error = QStringLiteral("Truncated PEA object data");
                    return false;
                }
                const char* payload = nullptr;
                readBytes(archive, &position, std::size_t(remaining), &payload);
                content.append(payload, int(remaining));
                objectHash.update(payload, std::size_t(remaining));
            } else {
                const char* sizeField = nullptr;
                if (!readBytes(archive, &position, 4, &sizeField)) {
                    if (error) *error = QStringLiteral("Truncated PEA compressed block size");
                    return false;
                }
                std::uint32_t packedSize = read32(sizeField);
                objectHash.update(sizeField, 4);
                while (remaining != 0) {
                    if (packedSize == 0 || packedSize > blockSize ||
                        !readBytes(archive, &position, packedSize, &field)) {
                        if (error) *error = QStringLiteral("Invalid or truncated PEA compressed block");
                        return false;
                    }
                    const QByteArray packed(field, int(packedSize));
                    if (!readBytes(archive, &position, 4, &sizeField)) {
                        if (error) *error = QStringLiteral("Truncated PEA block trailer");
                        return false;
                    }
                    const std::uint32_t trailerSize = read32(sizeField);
                    const std::uint32_t unpackedSize = static_cast<std::uint32_t>(
                        std::min<std::uint64_t>(remaining, blockSize));
                    if ((remaining > unpackedSize && trailerSize == 0) ||
                        (remaining == unpackedSize && trailerSize != unpackedSize) ||
                        (remaining > unpackedSize && trailerSize > blockSize)) {
                        if (error) *error = QStringLiteral("Invalid PEA compressed block sequence");
                        return false;
                    }
                    std::vector<std::uint8_t> decoded;
                    if (packedSize == unpackedSize) {
                        decoded.assign(reinterpret_cast<const std::uint8_t*>(packed.constData()),
                                       reinterpret_cast<const std::uint8_t*>(packed.constData()) + packed.size());
                    } else if (packedSize < unpackedSize) {
                        std::string inflateError;
                        if (!compression::inflateZlibExact(
                                reinterpret_cast<const std::uint8_t*>(packed.constData()),
                                std::size_t(packed.size()), unpackedSize, &decoded, &inflateError)) {
                            if (error) *error = QStringLiteral("Invalid PEA Deflate block: %1")
                                .arg(QString::fromStdString(inflateError));
                            return false;
                        }
                    } else {
                        if (error) *error = QStringLiteral("PEA stored block exceeds its output size");
                        return false;
                    }
                    content.append(reinterpret_cast<const char*>(decoded.data()), int(decoded.size()));
                    objectHash.update(reinterpret_cast<const char*>(decoded.data()), decoded.size());
                    remaining -= unpackedSize;
                    objectHash.update(sizeField, 4);
                    packedSize = trailerSize;
                }
            }
        }
        if (objectSize != 0 && !appendObjectTag(archive, &position, &objectHash,
                                                objectAlgorithm, error)) return false;
        const QStringList path = safePath(objectName);
        if (path.isEmpty()) {
            if (error) *error = QStringLiteral("Unsafe or empty PEA object path");
            return false;
        }
        ResourceEntry entry;
        entry.name = path.last();
        entry.hierarchyPath = path;
        entry.hierarchyPath.removeLast();
        entry.type = directory ? QStringLiteral("PEA_DIR") : QStringLiteral("PEA_FILE");
        entry.format = ModuleFormat::PEA;
        entry.isDirectory = directory;
        if (!directory) {
            entry.dataSize = fileSize;
            entry.isEmbeddedFile = true;
            entry.content = std::make_shared<fs::MemoryStore>(
                reinterpret_cast<const std::uint8_t*>(content.constData()),
                std::size_t(content.size()));
        }
        parsed.push_back(std::move(entry));
    }
    if (!ended) {
        if (error) *error = QStringLiteral("PEA end-of-archive trigger is missing");
        return false;
    }
    if (streamSize > 0) {
        if (std::size_t(streamSize) > std::size_t(archive.size()) - position) {
            if (error) *error = QStringLiteral("Truncated PEA stream checksum");
            return false;
        }
        PeaHash streamHash;
        if (!streamHash.reset(streamAlgorithm)) {
            if (error) *error = QStringLiteral("Unsupported PEA stream checksum algorithm %1")
                .arg(streamAlgorithm);
            return false;
        }
        streamHash.update(archive.constData(), position);
        if (streamHash.digest() != archive.mid(int(position), streamSize)) {
            if (error) *error = QStringLiteral("PEA stream checksum mismatch");
            return false;
        }
        position += std::size_t(streamSize);
    }
    if (position != std::size_t(archive.size())) {
        if (error) *error = QStringLiteral("Unexpected data after PEA stream");
        return false;
    }
    *resources = std::move(parsed);
    Q_UNUSED(logicalName);
    Q_UNUSED(openError);
    return true;
}

} // namespace

ModulePtr PeaModule::invalid(const QString& path, const QString& error)
{
    auto module = peare::makeUnique<PeaModule>();
    module->info_.filePath = path;
    module->info_.format = ModuleFormat::PEA;
    module->info_.description = QStringLiteral("PEA archive");
    module->info_.error = error;
    return ModulePtr(std::move(module));
}

bool PeaModule::hasHeader(const QByteArray& data)
{
    return data.size() >= 10 && static_cast<std::uint8_t>(data.at(0)) == 0xea &&
           static_cast<std::uint8_t>(data.at(1)) == 1;
}

ModulePtr PeaModule::open(const QString& filePath, const QString& password)
{
    QVector<QByteArray> volumes;
    QString error;
    if (!collectVolumes(filePath, &volumes, &error)) return invalid(filePath, error);
    if (!hasHeader(volumes.first())) return invalid(filePath, QStringLiteral("Invalid PEA header"));
    const int volumeAlgorithm = static_cast<std::uint8_t>(volumes.first().at(3));
    QByteArray logical;
    if (!validateVolumes(volumes, volumeAlgorithm, &logical, &error))
        return invalid(filePath, error);
    auto module = peare::makeUnique<PeaModule>();
    module->info_.filePath = filePath;
    module->info_.format = ModuleFormat::PEA;
    module->info_.description = QStringLiteral("PEA archive");
    if (!parseArchive(logical, filePath, password, &module->resources_, &error,
                      &module->info_.openError)) {
        module->info_.error = error;
    }
    return ModulePtr(std::move(module));
}

ModulePtr PeaModule::open(const QByteArray& data, const QString& logicalName,
                          const QString& password)
{
    if (data.size() > int(kMaxArchiveSize))
        return invalid(logicalName, QStringLiteral("PEA archive exceeds the supported size limit"));
    if (!hasHeader(data)) return invalid(logicalName, QStringLiteral("Invalid PEA header"));
    const int volumeAlgorithm = static_cast<std::uint8_t>(data.at(3));
    QVector<QByteArray> volumes;
    volumes.push_back(data);
    QByteArray logical;
    QString error;
    if (!validateVolumes(volumes, volumeAlgorithm, &logical, &error))
        return invalid(logicalName, error);
    auto module = peare::makeUnique<PeaModule>();
    module->info_.filePath = logicalName;
    module->info_.format = ModuleFormat::PEA;
    module->info_.description = QStringLiteral("PEA archive");
    if (!parseArchive(logical, logicalName, password, &module->resources_, &error,
                      &module->info_.openError)) {
        module->info_.error = error;
    }
    return ModulePtr(std::move(module));
}

} // namespace peare

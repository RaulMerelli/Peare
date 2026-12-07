#include "ZpaqCrypto.h"

#include <QCryptographicHash>
#include <QMessageAuthenticationCode>
#include <algorithm>
#include <vector>

namespace peare {
namespace zpaq {
namespace {

quint32 rotateLeft(quint32 value, unsigned count)
{
    return (value << count) | (value >> (32 - count));
}

quint32 readLe32(const char* p)
{
    const unsigned char* b = reinterpret_cast<const unsigned char*>(p);
    return quint32(b[0]) | (quint32(b[1]) << 8) | (quint32(b[2]) << 16) |
           (quint32(b[3]) << 24);
}

void writeLe32(char* p, quint32 value)
{
    p[0] = char(value);
    p[1] = char(value >> 8);
    p[2] = char(value >> 16);
    p[3] = char(value >> 24);
}

QByteArray pbkdf2Sha256(const QByteArray& password, const QByteArray& salt, int length)
{
    QByteArray output;
    output.reserve(length);
    quint32 block = 1;
    while (output.size() < length) {
        QByteArray input = salt;
        input.append(char(block >> 24));
        input.append(char(block >> 16));
        input.append(char(block >> 8));
        input.append(char(block));
        output.append(QMessageAuthenticationCode::hash(
            input, password, QCryptographicHash::Sha256));
        ++block;
    }
    output.truncate(length);
    return output;
}

void salsa208(quint32* block)
{
    quint32 x[16];
    std::copy(block, block + 16, x);
    for (int round = 0; round < 8; round += 2) {
        x[4] ^= rotateLeft(x[0] + x[12], 7);
        x[8] ^= rotateLeft(x[4] + x[0], 9);
        x[12] ^= rotateLeft(x[8] + x[4], 13);
        x[0] ^= rotateLeft(x[12] + x[8], 18);
        x[9] ^= rotateLeft(x[5] + x[1], 7);
        x[13] ^= rotateLeft(x[9] + x[5], 9);
        x[1] ^= rotateLeft(x[13] + x[9], 13);
        x[5] ^= rotateLeft(x[1] + x[13], 18);
        x[14] ^= rotateLeft(x[10] + x[6], 7);
        x[2] ^= rotateLeft(x[14] + x[10], 9);
        x[6] ^= rotateLeft(x[2] + x[14], 13);
        x[10] ^= rotateLeft(x[6] + x[2], 18);
        x[3] ^= rotateLeft(x[15] + x[11], 7);
        x[7] ^= rotateLeft(x[3] + x[15], 9);
        x[11] ^= rotateLeft(x[7] + x[3], 13);
        x[15] ^= rotateLeft(x[11] + x[7], 18);
        x[1] ^= rotateLeft(x[0] + x[3], 7);
        x[2] ^= rotateLeft(x[1] + x[0], 9);
        x[3] ^= rotateLeft(x[2] + x[1], 13);
        x[0] ^= rotateLeft(x[3] + x[2], 18);
        x[6] ^= rotateLeft(x[5] + x[4], 7);
        x[7] ^= rotateLeft(x[6] + x[5], 9);
        x[4] ^= rotateLeft(x[7] + x[6], 13);
        x[5] ^= rotateLeft(x[4] + x[7], 18);
        x[11] ^= rotateLeft(x[10] + x[9], 7);
        x[8] ^= rotateLeft(x[11] + x[10], 9);
        x[9] ^= rotateLeft(x[8] + x[11], 13);
        x[10] ^= rotateLeft(x[9] + x[8], 18);
        x[12] ^= rotateLeft(x[15] + x[14], 7);
        x[13] ^= rotateLeft(x[12] + x[15], 9);
        x[14] ^= rotateLeft(x[13] + x[12], 13);
        x[15] ^= rotateLeft(x[14] + x[13], 18);
    }
    for (int i = 0; i < 16; ++i) block[i] += x[i];
}

void blockMix(quint32* block, quint32* scratch)
{
    quint32 x[16];
    std::copy(block + 240, block + 256, x);
    for (int i = 0; i < 16; ++i) {
        for (int j = 0; j < 16; ++j) x[j] ^= block[i * 16 + j];
        salsa208(x);
        std::copy(x, x + 16, scratch + i * 16);
    }
    for (int i = 0; i < 8; ++i) {
        std::copy(scratch + (i * 2) * 16, scratch + (i * 2 + 1) * 16,
                  block + i * 16);
        std::copy(scratch + (i * 2 + 1) * 16, scratch + (i * 2 + 2) * 16,
                  block + (i + 8) * 16);
    }
}

QByteArray scryptKey(const QByteArray& passwordHash, const QByteArray& salt)
{
    const int blockBytes = 1024;
    QByteArray initial = pbkdf2Sha256(passwordHash, salt, blockBytes);
    quint32 block[256];
    for (int i = 0; i < 256; ++i) block[i] = readLe32(initial.constData() + i * 4);
    std::vector<quint32> memory(std::size_t(16384) * 256);
    quint32 scratch[256];
    for (std::size_t i = 0; i < 16384; ++i) {
        std::copy(block, block + 256, memory.begin() + i * 256);
        blockMix(block, scratch);
    }
    for (int i = 0; i < 16384; ++i) {
        const quint64 integer = quint64(block[240]) | (quint64(block[241]) << 32);
        const std::size_t row = std::size_t(integer & 16383U) * 256;
        for (int j = 0; j < 256; ++j) block[j] ^= memory[row + std::size_t(j)];
        blockMix(block, scratch);
    }
    QByteArray mixed(blockBytes, char(0));
    for (int i = 0; i < 256; ++i) writeLe32(mixed.data() + i * 4, block[i]);
    std::fill(block, block + 256, 0);
    std::fill(scratch, scratch + 256, 0);
    std::fill(memory.begin(), memory.end(), 0);
    return pbkdf2Sha256(passwordHash, mixed, 32);
}

quint8 multiply(quint8 a, quint8 b)
{
    quint8 result = 0;
    for (int i = 0; i < 8; ++i) {
        if (b & 1) result ^= a;
        const bool high = (a & 0x80) != 0;
        a = quint8(a << 1);
        if (high) a ^= 0x1b;
        b = quint8(b >> 1);
    }
    return result;
}

quint8 substitute(quint8 value)
{
    quint8 inverse = 0;
    if (value) {
        inverse = 1;
        quint8 base = value;
        unsigned power = 254;
        while (power) {
            if (power & 1) inverse = multiply(inverse, base);
            base = multiply(base, base);
            power >>= 1;
        }
    }
    const quint8 rotated1 = quint8((inverse << 1) | (inverse >> 7));
    const quint8 rotated2 = quint8((inverse << 2) | (inverse >> 6));
    const quint8 rotated3 = quint8((inverse << 3) | (inverse >> 5));
    const quint8 rotated4 = quint8((inverse << 4) | (inverse >> 4));
    return inverse ^ rotated1 ^ rotated2 ^ rotated3 ^ rotated4 ^ 0x63;
}

quint32 subWord(quint32 word)
{
    return (quint32(substitute(quint8(word >> 24))) << 24) |
           (quint32(substitute(quint8(word >> 16))) << 16) |
           (quint32(substitute(quint8(word >> 8))) << 8) |
           quint32(substitute(quint8(word)));
}

void aes256(const QByteArray& key, const quint8* input, quint8* output)
{
    quint32 words[60];
    for (int i = 0; i < 8; ++i) {
        const unsigned char* k = reinterpret_cast<const unsigned char*>(key.constData() + i * 4);
        words[i] = (quint32(k[0]) << 24) | (quint32(k[1]) << 16) |
                   (quint32(k[2]) << 8) | quint32(k[3]);
    }
    quint8 roundConstant = 1;
    for (int i = 8; i < 60; ++i) {
        quint32 temp = words[i - 1];
        if (i % 8 == 0) {
            temp = subWord((temp << 8) | (temp >> 24)) ^ (quint32(roundConstant) << 24);
            roundConstant = multiply(roundConstant, 2);
        } else if (i % 8 == 4) {
            temp = subWord(temp);
        }
        words[i] = words[i - 8] ^ temp;
    }

    quint8 state[16];
    std::copy(input, input + 16, state);
    const auto addRoundKey = [&state, &words](int round) {
        for (int column = 0; column < 4; ++column) {
            const quint32 word = words[round * 4 + column];
            for (int row = 0; row < 4; ++row)
                state[column * 4 + row] ^= quint8(word >> (24 - row * 8));
        }
    };
    addRoundKey(0);
    for (int round = 1; round <= 14; ++round) {
        for (int i = 0; i < 16; ++i) state[i] = substitute(state[i]);
        quint8 shifted[16];
        for (int row = 0; row < 4; ++row)
            for (int column = 0; column < 4; ++column)
                shifted[column * 4 + row] = state[((column + row) & 3) * 4 + row];
        std::copy(shifted, shifted + 16, state);
        if (round != 14) {
            for (int column = 0; column < 4; ++column) {
                quint8* c = state + column * 4;
                const quint8 a = c[0], b = c[1], d = c[2], e = c[3];
                c[0] = multiply(a, 2) ^ multiply(b, 3) ^ d ^ e;
                c[1] = a ^ multiply(b, 2) ^ multiply(d, 3) ^ e;
                c[2] = a ^ b ^ multiply(d, 2) ^ multiply(e, 3);
                c[3] = multiply(a, 3) ^ b ^ d ^ multiply(e, 2);
            }
        }
        addRoundKey(round);
    }
    std::copy(state, state + 16, output);
}

void incrementCounter(quint8* counter)
{
    for (int i = 15; i >= 0; --i) {
        if (++counter[i] != 0) break;
    }
}

void addCounterBlocks(quint8* counter, quint64 blocks)
{
    for (int i = 15; i >= 8 && blocks; --i) {
        const quint64 sum = quint64(counter[i]) + (blocks & 0xffU);
        counter[i] = quint8(sum);
        blocks = (blocks >> 8) + (sum >> 8);
    }
}

class DecryptedStore final : public fs::IByteStore {
public:
    DecryptedStore(fs::ByteStorePtr source, const QByteArray& password)
        : source_(std::move(source))
    {
        if (!source_ || source_->capacity() < 32 || password.isEmpty() ||
            password.contains('\0') || !source_->validate()) return;
        std::uint8_t saltBytes[32];
        if (!source_->readExactlyChecked(0, saltBytes, sizeof(saltBytes))) return;
        const QByteArray salt(reinterpret_cast<const char*>(saltBytes), sizeof(saltBytes));
        const QByteArray passwordHash = QCryptographicHash::hash(
            password, QCryptographicHash::Sha256);
        key_ = scryptKey(passwordHash, salt);
        std::copy(saltBytes, saltBytes + 8, counter_);
        std::fill(counter_ + 8, counter_ + 16, quint8(0));
        size_ = source_->capacity() - 32;
        valid_ = key_.size() == 32;
    }

    ~DecryptedStore() override
    {
        std::fill(key_.begin(), key_.end(), char(0));
    }

    std::int64_t capacity() const override { return valid_ ? size_ : -1; }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override
    {
        if (!valid_ || !dst || pos < 0 || count <= 0 || pos >= size_) return 0;
        const int length = int(std::min<std::int64_t>(
            std::min(count, kReadLimit), size_ - pos));
        std::vector<std::uint8_t> cipher(static_cast<std::size_t>(length), 0);
        if (!source_->readExactlyChecked(32 + pos, cipher.data(), length)) return 0;
        quint8 counter[16];
        std::copy(counter_, counter_ + 16, counter);
        const std::int64_t absolute = 32 + pos;
        addCounterBlocks(counter, quint64(absolute / 16));
        int skip = int(absolute % 16);
        int offset = 0;
        quint8 stream[16];
        while (offset < length) {
            aes256(key_, counter, stream);
            const int chunk = std::min(length - offset, 16 - skip);
            for (int i = 0; i < chunk; ++i)
                dst[offset + i] = std::uint8_t(cipher[std::size_t(offset + i)] ^ stream[skip + i]);
            offset += chunk;
            skip = 0;
            incrementCounter(counter);
        }
        return length;
    }

    bool validate() const override { return valid_ && source_ && source_->validate(); }

private:
    static const int kReadLimit = 64 * 1024;
    fs::ByteStorePtr source_;
    QByteArray key_;
    quint8 counter_[16] = {};
    std::int64_t size_ = -1;
    bool valid_ = false;
};

const int DecryptedStore::kReadLimit;

} // namespace

bool decryptArchive(const fs::ByteStorePtr& encrypted, const QByteArray& password,
                    fs::ByteStorePtr* plain)
{
    if (!plain || !encrypted || !encrypted->validate()) return false;
    const std::shared_ptr<DecryptedStore> store =
        std::make_shared<DecryptedStore>(encrypted, password);
    if (!store->validate()) return false;
    *plain = store;
    return true;
}

} // namespace zpaq
} // namespace peare

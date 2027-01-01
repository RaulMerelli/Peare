#include "LzfseDecoder.h"

#include <algorithm>
#include <array>

namespace peare {
namespace compression {
namespace {

const std::uint32_t kEnd = 0x24787662U;
const std::uint32_t kRaw = 0x2d787662U;
const std::uint32_t kLzvn = 0x6e787662U;
const std::uint32_t kCompressedV1 = 0x31787662U;
const std::uint32_t kCompressedV2 = 0x32787662U;

std::uint32_t readLe32(const std::vector<std::uint8_t>& data, std::size_t offset) {
    return std::uint32_t(data[offset]) | (std::uint32_t(data[offset + 1]) << 8) |
           (std::uint32_t(data[offset + 2]) << 16) |
           (std::uint32_t(data[offset + 3]) << 24);
}

std::uint64_t readLe64(const std::vector<std::uint8_t>& data, std::size_t offset) {
    return std::uint64_t(readLe32(data, offset)) |
           (std::uint64_t(readLe32(data, offset + 4)) << 32);
}

void appendLe32(std::vector<std::uint8_t>* data, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        data->push_back(static_cast<std::uint8_t>(value >> (i * 8)));
}

void appendLe64(std::vector<std::uint8_t>* data, std::uint64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        data->push_back(static_cast<std::uint8_t>(value >> (i * 8)));
}

void appendBits(std::vector<std::uint8_t>* bytes, std::uint32_t code,
                unsigned count, std::uint64_t* accumulator, unsigned* bits) {
    *accumulator |= std::uint64_t(code) << *bits;
    *bits += count;
    while (*bits >= 8) {
        bytes->push_back(static_cast<std::uint8_t>(*accumulator));
        *accumulator >>= 8;
        *bits -= 8;
    }
}

bool encodeFrequencyTable(const std::vector<std::uint16_t>& frequencies,
                          std::vector<std::uint8_t>* bytes) {
    if (!bytes) return false;
    std::uint64_t accumulator = 0;
    unsigned bits = 0;
    for (std::uint16_t frequency : frequencies) {
        std::uint32_t code = 0;
        unsigned count = 0;
        if (frequency == 0) { code = 0; count = 2; }
        else if (frequency == 1) { code = 2; count = 2; }
        else if (frequency == 2) { code = 1; count = 3; }
        else if (frequency == 3) { code = 5; count = 3; }
        else if (frequency == 4) { code = 3; count = 5; }
        else if (frequency == 5) { code = 11; count = 5; }
        else if (frequency == 6) { code = 19; count = 5; }
        else if (frequency == 7) { code = 27; count = 5; }
        else if (frequency <= 23) {
            code = 7U | (std::uint32_t(frequency - 8) << 4);
            count = 8;
        } else if (frequency <= 1047) {
            code = 15U | (std::uint32_t(frequency - 24) << 4);
            count = 14;
        } else {
            return false;
        }
        appendBits(bytes, code, count, &accumulator, &bits);
    }
    if (bits) bytes->push_back(static_cast<std::uint8_t>(accumulator));
    return true;
}

class ForwardBits {
public:
    ForwardBits(const std::vector<std::uint8_t>& bytes, std::size_t begin,
                std::size_t end)
        : bytes_(bytes), position_(begin * 8), end_(end * 8) {}

    bool read(unsigned count, std::uint32_t* value) {
        if (!peek(count, value)) return false;
        position_ += count;
        return true;
    }

    bool peek(unsigned count, std::uint32_t* value) const {
        if (!value || count > 24 || position_ > end_ || count > end_ - position_)
            return false;
        std::uint32_t result = 0;
        for (unsigned bit = 0; bit < count; ++bit) {
            const std::size_t at = position_ + bit;
            result |= std::uint32_t((bytes_[at / 8] >> (at % 8)) & 1U) << bit;
        }
        *value = result;
        return true;
    }

    std::size_t remainingBits() const { return end_ - position_; }

private:
    const std::vector<std::uint8_t>& bytes_;
    std::size_t position_;
    std::size_t end_;
};

class ReverseBits {
public:
    bool initialize(const std::vector<std::uint8_t>& bytes, std::size_t begin,
                    std::size_t end, int finalBits) {
        bytes_ = &bytes;
        begin_ = begin;
        if (end < begin || finalBits < -7 || finalBits > 0) return false;
        if (finalBits < 0) {
            if (end - begin < 8) return false;
            cursor_ = end - 8;
            count_ = static_cast<unsigned>(64 + finalBits);
        } else {
            if (end - begin < 7) return false;
            cursor_ = end - 7;
            count_ = 56;
        }
        accumulator_ = 0;
        for (std::size_t i = 0; i < end - cursor_; ++i)
            accumulator_ |= std::uint64_t(bytes[cursor_ + i]) << (8 * i);
        return (accumulator_ >> count_) == 0;
    }

    bool read(unsigned count, std::uint32_t* value) {
        if (!bytes_ || !value || count > 24) return false;
        while (count_ < count) {
            if (cursor_ <= begin_ || count_ > 56) return false;
            accumulator_ = (accumulator_ << 8) | (*bytes_)[--cursor_];
            count_ += 8;
        }
        count_ -= count;
        const std::uint64_t mask = count ? ((std::uint64_t(1) << count) - 1) : 0;
        *value = static_cast<std::uint32_t>((accumulator_ >> count_) & mask);
        if (count_ == 0)
            accumulator_ = 0;
        else
            accumulator_ &= (std::uint64_t(1) << count_) - 1;
        return true;
    }

private:
    const std::vector<std::uint8_t>* bytes_ = nullptr;
    std::size_t begin_ = 0;
    std::size_t cursor_ = 0;
    std::uint64_t accumulator_ = 0;
    unsigned count_ = 0;
};

struct StateEntry {
    std::uint16_t base = 0;
    std::uint8_t bits = 0;
    std::uint8_t symbol = 0;
};

struct ValueEntry {
    std::uint16_t stateBase = 0;
    std::uint8_t stateBits = 0;
    std::uint8_t valueBits = 0;
    std::int32_t valueBase = 0;
};

struct ValueTable {
    std::array<ValueEntry, 1024> entries;
    std::uint16_t size = 0;
};

bool makeStateTable(const std::vector<std::uint16_t>& frequencies,
                    std::uint16_t stateCount, std::vector<StateEntry>* table) {
    if (!table || frequencies.empty()) return false;
    std::uint32_t sum = 0;
    for (std::uint16_t frequency : frequencies) sum += frequency;
    if (sum != stateCount) return false;
    table->assign(stateCount, StateEntry());
    std::size_t base = 0;
    for (std::size_t symbol = 0; symbol < frequencies.size(); ++symbol) {
        const std::uint32_t frequency = frequencies[symbol];
        if (!frequency) continue;
        unsigned k = 0;
        while ((frequency << k) < stateCount) ++k;
        const std::uint32_t j0 = ((std::uint32_t(stateCount) * 2) >> k) - frequency;
        for (std::uint32_t j = 0; j < frequency; ++j) {
            StateEntry entry;
            entry.symbol = static_cast<std::uint8_t>(symbol);
            if (j < j0) {
                entry.bits = static_cast<std::uint8_t>(k);
                entry.base = static_cast<std::uint16_t>(((frequency + j) << k) - stateCount);
            } else {
                entry.bits = static_cast<std::uint8_t>(k - 1);
                entry.base = static_cast<std::uint16_t>((j - j0) << (k - 1));
            }
            (*table)[base + j] = entry;
        }
        base += frequency;
    }
    return base == stateCount;
}

bool makeValueTable(const std::vector<std::uint16_t>& frequencies,
                    std::uint16_t stateCount, const std::vector<std::uint8_t>& extraBits,
                    const std::vector<std::int32_t>& valueBases, ValueTable* table) {
    if (!table || frequencies.size() != extraBits.size() ||
        frequencies.size() != valueBases.size() || stateCount > table->entries.size())
        return false;
    std::uint32_t sum = 0;
    for (std::uint16_t frequency : frequencies) sum += frequency;
    if (sum != stateCount) return false;
    table->size = stateCount;
    std::size_t base = 0;
    for (std::size_t symbol = 0; symbol < frequencies.size(); ++symbol) {
        const std::uint32_t frequency = frequencies[symbol];
        if (!frequency) continue;
        unsigned k = 0;
        while ((frequency << k) < stateCount) ++k;
        const std::uint32_t j0 = ((std::uint32_t(stateCount) * 2) >> k) - frequency;
        for (std::uint32_t j = 0; j < frequency; ++j) {
            ValueEntry entry;
            entry.valueBits = extraBits[symbol];
            entry.valueBase = valueBases[symbol];
            if (j < j0) {
                entry.stateBits = static_cast<std::uint8_t>(k);
                entry.stateBase = static_cast<std::uint16_t>(((frequency + j) << k) - stateCount);
            } else {
                entry.stateBits = static_cast<std::uint8_t>(k - 1);
                entry.stateBase = static_cast<std::uint16_t>((j - j0) << (k - 1));
            }
            table->entries[base + j] = entry;
        }
        base += frequency;
    }
    return base == stateCount;
}

bool decodeValue(std::uint16_t* state, const ValueTable& table, ReverseBits* bits,
                 std::uint32_t* value) {
    if (!state || !bits || !value || *state >= table.size) return false;
    const ValueEntry& entry = table.entries[*state];
    std::uint32_t encoded = 0;
    const unsigned total = entry.stateBits + entry.valueBits;
    if (!bits->read(total, &encoded)) return false;
    const std::uint32_t lowMask = entry.valueBits
                                      ? ((std::uint32_t(1) << entry.valueBits) - 1)
                                      : 0;
    const std::uint32_t next = entry.stateBase + (encoded >> entry.valueBits);
    if (next >= table.size) return false;
    *state = static_cast<std::uint16_t>(next);
    *value = static_cast<std::uint32_t>(entry.valueBase) + (encoded & lowMask);
    return true;
}

bool decodeLiteral(std::uint16_t* state, const std::vector<StateEntry>& table,
                   ReverseBits* bits, std::uint8_t* value) {
    if (!state || !bits || !value || *state >= table.size()) return false;
    const StateEntry& entry = table[*state];
    std::uint32_t extra = 0;
    if (!bits->read(entry.bits, &extra)) return false;
    const std::uint32_t next = entry.base + extra;
    if (next >= table.size()) return false;
    *state = static_cast<std::uint16_t>(next);
    *value = entry.symbol;
    return true;
}

bool decodeFrequency(ForwardBits* bits, std::uint16_t* value) {
    static const std::uint8_t nbits[32] = {
        2, 3, 2, 5, 2, 3, 2, 8, 2, 3, 2, 5, 2, 3, 2, 14,
        2, 3, 2, 5, 2, 3, 2, 8, 2, 3, 2, 5, 2, 3, 2, 14};
    static const std::int8_t values[32] = {
        0, 2, 1, 4, 0, 3, 1, -1, 0, 2, 1, 5, 0, 3, 1, -1,
        0, 2, 1, 6, 0, 3, 1, -1, 0, 2, 1, 7, 0, 3, 1, -1};
    std::uint32_t prefix = 0;
    if (!bits || !value || !bits->peek(5, &prefix)) return false;
    const unsigned count = nbits[prefix];
    std::uint32_t code = 0;
    if (!bits->read(count, &code)) return false;
    if (count > 5) {
        const unsigned extraBits = count == 8 ? 4 : 10;
        const std::uint32_t extra = (code >> 4) & ((1U << extraBits) - 1);
        *value = static_cast<std::uint16_t>(count == 8 ? 8 + extra : 24 + extra);
        return true;
    }
    *value = static_cast<std::uint16_t>(values[prefix]);
    return true;
}

bool decodeV2(const std::vector<std::uint8_t>& input, std::size_t header,
              std::size_t* next, std::size_t expectedSize,
              std::vector<std::uint8_t>* output) {
    if (header > input.size() || input.size() - header < 32) return false;
    const std::uint32_t rawBytes = readLe32(input, header + 4);
    const std::uint64_t packed0 = readLe64(input, header + 8);
    const std::uint64_t packed1 = readLe64(input, header + 16);
    const std::uint64_t packed2 = readLe64(input, header + 24);
    const std::uint32_t literalCount = static_cast<std::uint32_t>(packed0 & 0xfffffU);
    const std::uint32_t literalBytes = static_cast<std::uint32_t>((packed0 >> 20) & 0xfffffU);
    const std::uint32_t matchCount = static_cast<std::uint32_t>((packed0 >> 40) & 0xfffffU);
    const int literalBits = static_cast<int>((packed0 >> 60) & 7U) - 7;
    const std::uint32_t literalStates[4] = {
        static_cast<std::uint32_t>(packed1 & 0x3ffU),
        static_cast<std::uint32_t>((packed1 >> 10) & 0x3ffU),
        static_cast<std::uint32_t>((packed1 >> 20) & 0x3ffU),
        static_cast<std::uint32_t>((packed1 >> 30) & 0x3ffU)};
    const std::uint32_t lmdBytes = static_cast<std::uint32_t>((packed1 >> 40) & 0xfffffU);
    const int lmdBits = static_cast<int>((packed1 >> 60) & 7U) - 7;
    const std::uint32_t headerSize = static_cast<std::uint32_t>(packed2);
    const std::uint32_t lState = static_cast<std::uint32_t>((packed2 >> 32) & 0x3ffU);
    const std::uint32_t mState = static_cast<std::uint32_t>((packed2 >> 42) & 0x3ffU);
    const std::uint32_t dState = static_cast<std::uint32_t>((packed2 >> 52) & 0x3ffU);
    if (headerSize < 32 || headerSize > input.size() - header ||
        literalCount > 40000 || matchCount > 10000 || literalCount % 4 != 0 ||
        output->size() > expectedSize || rawBytes > expectedSize - output->size() ||
        lState >= 64 || mState >= 64 ||
        dState >= 256 || literalStates[0] >= 1024 || literalStates[1] >= 1024 ||
        literalStates[2] >= 1024 || literalStates[3] >= 1024)
        return false;
    if (literalBytes > input.size() - header - headerSize ||
        lmdBytes > input.size() - header - headerSize - literalBytes)
        return false;

    ForwardBits frequencyBits(input, header + 32, header + headerSize);
    std::vector<std::uint16_t> lFreq(20), mFreq(20), dFreq(64), literalFreq(256);
    std::vector<std::uint16_t>* frequencySets[] = {&lFreq, &mFreq, &dFreq, &literalFreq};
    for (std::vector<std::uint16_t>* set : frequencySets) {
        for (std::uint16_t& frequency : *set) {
            if (!decodeFrequency(&frequencyBits, &frequency)) return false;
        }
    }
    if (frequencyBits.remainingBits() >= 8) return false;
    std::uint32_t padding = 0;
    if (frequencyBits.remainingBits() &&
        (!frequencyBits.read(static_cast<unsigned>(frequencyBits.remainingBits()), &padding) ||
         padding != 0))
        return false;

    std::vector<StateEntry> literalTable;
    if (!makeStateTable(literalFreq, 1024, &literalTable)) return false;
    static const std::uint8_t lExtra[20] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 3, 5, 8};
    static const std::int32_t lBase[20] = {
        0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 28, 60};
    static const std::uint8_t mExtra[20] = {
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 3, 5, 8, 11};
    static const std::int32_t mBase[20] = {
        0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 24, 56, 312};
    static const std::int32_t dBase[64] = {
        0, 1, 2, 3, 4, 6, 8, 10, 12, 16, 20, 24, 28, 36, 44, 52,
        60, 76, 92, 108, 124, 156, 188, 220, 252, 316, 380, 444, 508, 636,
        764, 892, 1020, 1276, 1532, 1788, 2044, 2556, 3068, 3580, 4092, 5116,
        6140, 7164, 8188, 10236, 12284, 14332, 16380, 20476, 24572, 28668,
        32764, 40956, 49148, 57340, 65532, 81916, 98300, 114684, 131068,
        163836, 196604, 229372};
    std::vector<std::uint8_t> dExtra(64);
    std::vector<std::int32_t> dBases(dBase, dBase + 64);
    for (std::size_t i = 0; i < dExtra.size(); ++i)
        dExtra[i] = static_cast<std::uint8_t>(i / 4);
    ValueTable lTable, mTable, dTable;
    if (!makeValueTable(lFreq, 64, std::vector<std::uint8_t>(lExtra, lExtra + 20),
                        std::vector<std::int32_t>(lBase, lBase + 20), &lTable) ||
        !makeValueTable(mFreq, 64, std::vector<std::uint8_t>(mExtra, mExtra + 20),
                        std::vector<std::int32_t>(mBase, mBase + 20), &mTable) ||
        !makeValueTable(dFreq, 256, dExtra, dBases, &dTable))
        return false;

    const std::size_t payload = header + headerSize;
    const std::size_t lmdPayload = payload + literalBytes;
    ReverseBits literalReader, lmdReader;
    if (!literalReader.initialize(input, payload, lmdPayload, literalBits) ||
        !lmdReader.initialize(input, lmdPayload, lmdPayload + lmdBytes, lmdBits))
        return false;
    std::vector<std::uint8_t> literals;
    literals.reserve(literalCount);
    std::uint16_t litState[4] = {static_cast<std::uint16_t>(literalStates[0]),
                                 static_cast<std::uint16_t>(literalStates[1]),
                                 static_cast<std::uint16_t>(literalStates[2]),
                                 static_cast<std::uint16_t>(literalStates[3])};
    for (std::uint32_t i = 0; i < literalCount; ++i) {
        std::uint8_t byte = 0;
        if (!decodeLiteral(&litState[i & 3], literalTable, &literalReader, &byte))
            return false;
        literals.push_back(byte);
    }

    std::vector<std::uint8_t> decoded;
    decoded.reserve(rawBytes);
    std::size_t literalOffset = 0;
    std::uint16_t stateL = static_cast<std::uint16_t>(lState);
    std::uint16_t stateM = static_cast<std::uint16_t>(mState);
    std::uint16_t stateD = static_cast<std::uint16_t>(dState);
    std::uint32_t previousDistance = 0;
    for (std::uint32_t i = 0; i < matchCount; ++i) {
        std::uint32_t literalLength = 0, matchLength = 0, distance = 0;
        if (!decodeValue(&stateL, lTable, &lmdReader, &literalLength) ||
            !decodeValue(&stateM, mTable, &lmdReader, &matchLength) ||
            !decodeValue(&stateD, dTable, &lmdReader, &distance))
            return false;
        if (distance == 0) distance = previousDistance;
        else previousDistance = distance;
        if (literalLength > literals.size() - literalOffset ||
            literalLength > rawBytes - decoded.size())
            return false;
        decoded.insert(decoded.end(), literals.begin() + literalOffset,
                       literals.begin() + literalOffset + literalLength);
        literalOffset += literalLength;
        if (matchLength > rawBytes - decoded.size() || distance == 0 ||
            distance > decoded.size())
            return false;
        for (std::uint32_t j = 0; j < matchLength; ++j)
            decoded.push_back(decoded[decoded.size() - distance]);
    }
    if (literalOffset > literals.size() || literals.size() - literalOffset > 3 ||
        decoded.size() != rawBytes)
        return false;
    output->insert(output->end(), decoded.begin(), decoded.end());
    *next = lmdPayload + lmdBytes;
    return true;
}

bool decodeV1(const std::vector<std::uint8_t>& input, std::size_t header,
              std::size_t* next, std::size_t expectedSize,
              std::vector<std::uint8_t>* output) {
    const std::size_t fixedSize = 772;
    if (header > input.size() || input.size() - header < fixedSize) return false;
    const std::uint32_t rawBytes = readLe32(input, header + 4);
    const std::uint32_t payloadBytes = readLe32(input, header + 8);
    const std::uint32_t literalCount = readLe32(input, header + 12);
    const std::uint32_t matchCount = readLe32(input, header + 16);
    const std::uint32_t literalBytes = readLe32(input, header + 20);
    const std::uint32_t lmdBytes = readLe32(input, header + 24);
    const int literalBits = static_cast<int>(readLe32(input, header + 28));
    const int lmdBits = static_cast<int>(readLe32(input, header + 40));
    if (payloadBytes != literalBytes + std::uint64_t(lmdBytes) ||
        payloadBytes > input.size() - header - fixedSize ||
        literalBits < -7 || literalBits > 0 || lmdBits < -7 || lmdBits > 0)
        return false;

    std::uint64_t packed0 = literalCount;
    packed0 |= std::uint64_t(literalBytes) << 20;
    packed0 |= std::uint64_t(matchCount) << 40;
    packed0 |= std::uint64_t(literalBits + 7) << 60;
    std::uint64_t packed1 = 0;
    for (unsigned i = 0; i < 4; ++i)
        packed1 |= std::uint64_t(std::uint32_t(input[header + 32 + i * 2]) |
                                (std::uint32_t(input[header + 33 + i * 2]) << 8))
                   << (i * 10);
    packed1 |= std::uint64_t(lmdBytes) << 40;
    packed1 |= std::uint64_t(lmdBits + 7) << 60;
    const std::uint32_t lState = std::uint32_t(input[header + 44]) |
                                 (std::uint32_t(input[header + 45]) << 8);
    const std::uint32_t mState = std::uint32_t(input[header + 46]) |
                                 (std::uint32_t(input[header + 47]) << 8);
    const std::uint32_t dState = std::uint32_t(input[header + 48]) |
                                 (std::uint32_t(input[header + 49]) << 8);

    std::vector<std::uint16_t> frequencies;
    frequencies.reserve(360);
    for (std::size_t offset = header + 50; offset < header + fixedSize; offset += 2)
        frequencies.push_back(static_cast<std::uint16_t>(input[offset] |
                                  (std::uint16_t(input[offset + 1]) << 8)));
    if (frequencies.size() != 360) return false;
    std::vector<std::uint8_t> encodedFrequencies;
    if (!encodeFrequencyTable(frequencies, &encodedFrequencies)) return false;
    const std::uint32_t v2HeaderSize =
        static_cast<std::uint32_t>(32 + encodedFrequencies.size());
    std::uint64_t packed2 = v2HeaderSize;
    packed2 |= std::uint64_t(lState) << 32;
    packed2 |= std::uint64_t(mState) << 42;
    packed2 |= std::uint64_t(dState) << 52;

    std::vector<std::uint8_t> converted;
    converted.reserve(32 + encodedFrequencies.size() + payloadBytes);
    appendLe32(&converted, kCompressedV2);
    appendLe32(&converted, rawBytes);
    appendLe64(&converted, packed0);
    appendLe64(&converted, packed1);
    appendLe64(&converted, packed2);
    converted.insert(converted.end(), encodedFrequencies.begin(), encodedFrequencies.end());
    converted.insert(converted.end(), input.begin() + header + fixedSize,
                     input.begin() + header + fixedSize + payloadBytes);
    std::size_t convertedNext = 0;
    if (!decodeV2(converted, 0, &convertedNext, expectedSize, output) ||
        convertedNext != converted.size())
        return false;
    *next = header + fixedSize + payloadBytes;
    return true;
}

bool decodeLzvn(const std::vector<std::uint8_t>& input, std::size_t begin,
                std::size_t end, std::size_t expected,
                std::vector<std::uint8_t>* output) {
    if (!output || begin > end || end > input.size()) return false;
    std::vector<std::uint8_t> decoded;
    decoded.reserve(expected);
    std::size_t cursor = begin;
    std::size_t previousDistance = 0;
    while (cursor < end) {
        const std::uint8_t opcode = input[cursor];
        if (opcode == 6) {
            if (end - cursor != 8 || decoded.size() != expected) return false;
            output->insert(output->end(), decoded.begin(), decoded.end());
            return true;
        }

        std::size_t opcodeBytes = 1;
        std::size_t literalLength = 0;
        std::size_t matchLength = 0;
        std::size_t distance = previousDistance;
        bool hasMatch = false;
        bool hasLiteral = false;
        if (opcode == 224) {
            if (end - cursor < 2) return false;
            opcodeBytes = 2;
            literalLength = std::size_t(input[cursor + 1]) + 16;
            hasLiteral = true;
        } else if (opcode >= 225 && opcode <= 239) {
            literalLength = opcode & 15U;
            hasLiteral = true;
        } else if (opcode == 240) {
            if (end - cursor < 2) return false;
            opcodeBytes = 2;
            matchLength = std::size_t(input[cursor + 1]) + 16;
            hasMatch = true;
        } else if (opcode >= 241) {
            matchLength = opcode & 15U;
            hasMatch = true;
        } else if (opcode >= 160 && opcode <= 191) {
            if (end - cursor < 3) return false;
            opcodeBytes = 3;
            const std::uint16_t tail = std::uint16_t(input[cursor + 1]) |
                                       (std::uint16_t(input[cursor + 2]) << 8);
            literalLength = (opcode >> 3) & 3U;
            matchLength = (((opcode & 7U) << 2) | (tail & 3U)) + 3;
            distance = (tail >> 2) & 0x3fffU;
            hasLiteral = true;
            hasMatch = true;
        } else if (opcode == 14 || opcode == 22) {
            ++cursor;
            continue;
        } else {
            const unsigned low = opcode & 7U;
            bool smallDistance = false;
            bool largeDistance = false;
            bool previousDistanceOnly = false;
            if (opcode < 64) {
                if (low <= 5) smallDistance = true;
                else if (low == 7 && opcode <= 23) largeDistance = true;
            } else if ((opcode >= 64 && opcode <= 111) ||
                       (opcode >= 128 && opcode <= 159) ||
                       (opcode >= 192 && opcode <= 207)) {
                if (low <= 5) smallDistance = true;
                else if (low == 6) previousDistanceOnly = true;
                else largeDistance = true;
            }
            if (!smallDistance && !largeDistance && !previousDistanceOnly)
                return false;
            literalLength = (opcode >> 6) & 3U;
            matchLength = ((opcode >> 3) & 7U) + 3;
            hasLiteral = true;
            hasMatch = true;
            if (smallDistance) {
                if (end - cursor < 2) return false;
                opcodeBytes = 2;
                distance = (std::size_t(low) << 8) | input[cursor + 1];
            } else if (largeDistance) {
                if (end - cursor < 3) return false;
                opcodeBytes = 3;
                distance = std::size_t(input[cursor + 1]) |
                           (std::size_t(input[cursor + 2]) << 8);
            }
        }

        if (hasMatch && distance == 0) return false;
        if (hasLiteral) {
            if (opcodeBytes > end - cursor || literalLength > end - cursor - opcodeBytes)
                return false;
            const std::size_t literalStart = cursor + opcodeBytes;
            if (literalLength > expected - decoded.size()) return false;
            decoded.insert(decoded.end(), input.begin() + literalStart,
                           input.begin() + literalStart + literalLength);
            cursor = literalStart + literalLength;
        } else {
            cursor += opcodeBytes;
        }
        if (hasMatch) {
            if (distance > decoded.size() || matchLength > expected - decoded.size())
                return false;
            for (std::size_t i = 0; i < matchLength; ++i)
                decoded.push_back(decoded[decoded.size() - distance]);
            previousDistance = distance;
        }
    }
    return false;
}

}  // namespace

bool decodeLzfse(const std::vector<std::uint8_t>& input, std::size_t expectedSize,
                 std::vector<std::uint8_t>* output) {
    if (!output) return false;
    std::vector<std::uint8_t> decoded;
    decoded.reserve(expectedSize);
    std::size_t cursor = 0;
    while (cursor + 4 <= input.size()) {
        const std::uint32_t magic = readLe32(input, cursor);
        if (magic == kEnd) {
            cursor += 4;
            if (cursor != input.size() || decoded.size() != expectedSize) return false;
            output->swap(decoded);
            return true;
        }
        if (magic == kRaw) {
            if (input.size() - cursor < 8) return false;
            const std::uint32_t rawBytes = readLe32(input, cursor + 4);
            cursor += 8;
            if (rawBytes > input.size() - cursor || rawBytes > expectedSize - decoded.size())
                return false;
            decoded.insert(decoded.end(), input.begin() + cursor,
                           input.begin() + cursor + rawBytes);
            cursor += rawBytes;
            continue;
        }
        if (magic == kLzvn) {
            if (input.size() - cursor < 12) return false;
            const std::uint32_t rawBytes = readLe32(input, cursor + 4);
            const std::uint32_t payloadBytes = readLe32(input, cursor + 8);
            cursor += 12;
            if (payloadBytes > input.size() - cursor ||
                rawBytes > expectedSize - decoded.size())
                return false;
            std::vector<std::uint8_t> block;
            if (!decodeLzvn(input, cursor, cursor + payloadBytes, rawBytes, &block) ||
                block.size() != rawBytes)
                return false;
            decoded.insert(decoded.end(), block.begin(), block.end());
            cursor += payloadBytes;
            continue;
        }
        if (magic == kCompressedV2) {
            std::size_t next = 0;
            if (!decodeV2(input, cursor, &next, expectedSize, &decoded) || next <= cursor)
                return false;
            cursor = next;
            continue;
        }
        if (magic == kCompressedV1) {
            std::size_t next = 0;
            if (!decodeV1(input, cursor, &next, expectedSize, &decoded) || next <= cursor)
                return false;
            cursor = next;
            continue;
        }
        return false;
    }
    return false;
}

}  // namespace compression
}  // namespace peare

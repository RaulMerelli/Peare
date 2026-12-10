#include "UpxNrvDecoder.h"

#include <limits>

namespace peare {
namespace compression {
namespace {

class BitStream {
public:
    BitStream(const std::uint8_t* data, std::size_t size, unsigned method)
        : data_(data), size_(size), width_(method % 3 == 2 ? 32 : method % 3 == 0 ? 8 : 16),
          position_(0), buffer_(0), remaining_(0), failed_(false) {}

    bool bit(unsigned* value)
    {
        if (!value || failed_) return false;
        if (width_ == 8) {
            if (buffer_ & 0x7fu) {
                buffer_ <<= 1;
            } else {
                if (position_ >= size_) return fail();
                buffer_ = unsigned(data_[position_++]) * 2u + 1u;
            }
            *value = (buffer_ >> 8) & 1u;
            return true;
        }
        if (!remaining_) {
            const std::size_t count = width_ / 8;
            if (count > size_ - position_) return fail();
            buffer_ = 0;
            for (std::size_t i = 0; i < count; ++i)
                buffer_ |= std::uint32_t(data_[position_ + i]) << (8 * i);
            position_ += count;
            remaining_ = width_;
        }
        *value = (buffer_ >> --remaining_) & 1u;
        return true;
    }

    bool byte(std::uint8_t* value)
    {
        if (!value || failed_ || position_ >= size_) return fail();
        *value = data_[position_++];
        return true;
    }

    std::size_t position() const { return position_; }
    bool failed() const { return failed_; }

private:
    bool fail() { failed_ = true; return false; }
    const std::uint8_t* data_;
    std::size_t size_;
    unsigned width_;
    std::size_t position_;
    std::uint32_t buffer_;
    unsigned remaining_;
    bool failed_;
};

bool readLongLength(BitStream& bits, std::uint32_t* length, unsigned addend)
{
    std::uint32_t value = 1;
    unsigned bit = 0;
    do {
        if (!bits.bit(&bit) || value > (std::numeric_limits<std::uint32_t>::max() >> 1))
            return false;
        value = value * 2u + bit;
        if (!bits.bit(&bit)) return false;
    } while (!bit);
    if (value > std::numeric_limits<std::uint32_t>::max() - addend) return false;
    *length = value + addend;
    return true;
}

bool appendMatch(std::vector<std::uint8_t>* output, std::uint32_t distance,
                 std::uint32_t matchLength, std::size_t outputLimit)
{
    if (!distance || distance > output->size() || matchLength >= outputLimit - output->size()) {
        return false;
    }
    const std::size_t count = std::size_t(matchLength) + 1;
    for (std::size_t i = 0; i < count; ++i)
        output->push_back((*output)[output->size() - distance]);
    return true;
}

bool decode(const std::uint8_t* input, std::size_t inputSize, std::size_t outputSize,
            unsigned method, std::vector<std::uint8_t>* output)
{
    BitStream bits(input, inputSize, method);
    const unsigned family = (method - 2) / 3;
    std::uint32_t lastDistance = 1;
    unsigned bit = 0;
    while (!bits.failed()) {
        while (true) {
            if (!bits.bit(&bit)) return false;
            if (!bit) break;
            std::uint8_t literal = 0;
            if (output->size() >= outputSize || !bits.byte(&literal)) return false;
            output->push_back(literal);
        }

        std::uint32_t code = 1;
        if (family == 0) {
            do {
                if (!bits.bit(&bit) || code > 0x01000002u) return false;
                code = code * 2u + bit;
                if (!bits.bit(&bit)) return false;
            } while (!bit);
        } else {
            for (;;) {
                if (!bits.bit(&bit) || code > 0x01000002u) return false;
                code = code * 2u + bit;
                if (!bits.bit(&bit)) return false;
                if (bit) break;
                if (!bits.bit(&bit) || code < 1 || code > 0x01000002u) return false;
                code = (code - 1u) * 2u + bit;
            }
        }

        std::uint32_t distance = 0;
        std::uint32_t length = 0;
        if (code == 2) {
            distance = lastDistance;
            if (family != 0 && !bits.bit(&bit)) return false;
            if (family != 0) length = bit;
        } else {
            std::uint8_t low = 0;
            if (code < 3 || !bits.byte(&low)) return false;
            const std::uint32_t packed = (code - 3u) * 256u + low;
            if (packed == 0xffffffffu) {
                return bits.position() == inputSize && output->size() == outputSize;
            }
            if (family == 0) {
                distance = packed + 1u;
            } else {
                length = (~packed) & 1u;
                distance = (packed >> 1) + 1u;
            }
            lastDistance = distance;
        }

        if (family == 2) {
            if (length) {
                if (!bits.bit(&bit)) return false;
                length = 1u + bit;
            } else {
                if (!bits.bit(&bit)) return false;
                if (bit) {
                    if (!bits.bit(&bit)) return false;
                    length = 3u + bit;
                } else {
                    if (!bits.bit(&bit)) return false;
                    length = 2u + bit;
                    do {
                        if (!bits.bit(&bit)) return false;
                        if (bit) break;
                        if (!bits.bit(&bit) || length > (std::numeric_limits<std::uint32_t>::max() >> 1))
                            return false;
                        length = length * 2u + bit;
                    } while (true);
                    if (length > std::numeric_limits<std::uint32_t>::max() - 3u) return false;
                    length += 3u;
                }
            }
        } else {
            if (family == 0) {
                if (!bits.bit(&bit)) return false;
                length = bit;
            }
            if (!bits.bit(&bit)) return false;
            length = length * 2u + bit;
            if (!length && !readLongLength(bits, &length, 2)) return false;
        }

        const std::uint32_t threshold = family == 0 ? 0x0d00u : 0x0500u;
        if (distance > threshold) {
            if (length == std::numeric_limits<std::uint32_t>::max()) return false;
            ++length;
        }
        if (!appendMatch(output, distance, length, outputSize)) return false;
    }
    return false;
}

} // namespace

bool decodeUpxNrv(const std::uint8_t* input, std::size_t inputSize,
                  std::size_t outputSize, unsigned method,
                  std::vector<std::uint8_t>* output)
{
    if (!output || (!input && inputSize) || method < 2 || method > 10 ||
        outputSize > output->max_size()) return false;
    std::vector<std::uint8_t> result;
    try {
        result.reserve(outputSize);
    } catch (...) {
        return false;
    }
    if (!decode(input, inputSize, outputSize, method, &result)) return false;
    output->swap(result);
    return true;
}

} // namespace compression
} // namespace peare

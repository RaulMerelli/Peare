#include "Lz4Block.h"

#include <limits>

namespace peare {

namespace {

bool appendBlock(const std::uint8_t* input, std::size_t inputSize,
                 std::vector<std::uint8_t>* output, std::size_t maxOutputSize,
                 bool exactOutputSize, std::size_t* outputBytes) {
    if (!output || (inputSize && !input)) return false;
    if (maxOutputSize > std::numeric_limits<std::size_t>::max() - output->size()) return false;
    const std::size_t start = output->size();
    const std::size_t end = start + maxOutputSize;
    output->reserve(end);
    std::size_t in = 0;
    while (in < inputSize) {
        const std::uint8_t token = input[in++];
        std::size_t literalLength = token >> 4;
        if (literalLength == 15) {
            std::uint8_t extension = 255;
            while (extension == 255) {
                if (in >= inputSize) return false;
                extension = input[in++];
                if (literalLength > maxOutputSize || extension > maxOutputSize - literalLength)
                    return false;
                literalLength += extension;
            }
        }
        if (literalLength > inputSize - in || literalLength > end - output->size())
            return false;
        output->insert(output->end(), input + in, input + in + literalLength);
        in += literalLength;
        if (in == inputSize) break;
        if (inputSize - in < 2) return false;
        const std::size_t distance = std::size_t(input[in]) |
                                     (std::size_t(input[in + 1]) << 8);
        in += 2;
        if (!distance || distance > output->size()) return false;
        std::size_t matchLength = (token & 0x0fu) + 4u;
        if ((token & 0x0fu) == 15u) {
            std::uint8_t extension = 255;
            while (extension == 255) {
                if (in >= inputSize) return false;
                extension = input[in++];
                if (matchLength > maxOutputSize || extension > maxOutputSize - matchLength)
                    return false;
                matchLength += extension;
            }
        }
        if (matchLength > end - output->size()) return false;
        for (std::size_t i = 0; i < matchLength; ++i)
            output->push_back((*output)[output->size() - distance]);
    }
    const std::size_t produced = output->size() - start;
    if (outputBytes) *outputBytes = produced;
    return exactOutputSize ? produced == maxOutputSize : produced <= maxOutputSize;
}

}  // namespace

bool appendLz4Block(const std::uint8_t* input, std::size_t inputSize,
                    std::vector<std::uint8_t>* output, std::size_t outputSize) {
    return appendBlock(input, inputSize, output, outputSize, true, nullptr);
}

bool appendLz4BlockBounded(const std::uint8_t* input, std::size_t inputSize,
                           std::vector<std::uint8_t>* output,
                           std::size_t maxOutputSize, std::size_t* outputBytes) {
    if (outputBytes) *outputBytes = 0;
    return appendBlock(input, inputSize, output, maxOutputSize, false, outputBytes);
}

bool decompressLz4Block(const std::uint8_t* input, std::size_t inputSize,
                        std::vector<std::uint8_t>* output, std::size_t outputSize) {
    if (!output || (inputSize && !input)) return false;
    output->clear();
    return appendLz4Block(input, inputSize, output, outputSize);
}

}  // namespace peare

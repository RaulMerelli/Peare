#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace peare {
namespace compression {

bool decodeUpxNrv(const std::uint8_t* input, std::size_t inputSize,
                  std::size_t outputSize, unsigned method,
                  std::vector<std::uint8_t>* output);

} // namespace compression
} // namespace peare

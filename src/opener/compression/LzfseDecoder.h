#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace peare {
namespace compression {

bool decodeLzfse(const std::vector<std::uint8_t>& input, std::size_t expectedSize,
                 std::vector<std::uint8_t>* output);

}  // namespace compression
}  // namespace peare

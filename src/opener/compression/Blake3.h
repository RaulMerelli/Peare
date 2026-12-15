#pragma once

#include <cstddef>
#include <cstdint>
#include <array>

namespace peare {

std::array<std::uint8_t, 16> blake3_128(const std::uint8_t* data, std::size_t size);

}

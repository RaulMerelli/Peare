#pragma once

#include "DiscStore.h"
#include <string>

namespace peare {
namespace fs {

bool hasHdxPrefix(const std::uint8_t* data, std::size_t size);
ByteStorePtr openHdxDisk(const ByteStorePtr& source, std::string* error);

}  // namespace fs
}  // namespace peare

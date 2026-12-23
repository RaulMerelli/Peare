#pragma once

#include "DiscStore.h"

#include <string>

namespace peare {
namespace fs {

bool hasCloopPrefix(const std::uint8_t* data, std::size_t size);
bool isCloopDisk(const ByteStorePtr& file);
ByteStorePtr openCloopDisk(const ByteStorePtr& file, std::string* error);

}  // namespace fs
}  // namespace peare

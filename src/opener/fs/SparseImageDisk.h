#pragma once

#include "DiscStore.h"
#include <string>

namespace peare {
namespace fs {

ByteStorePtr openSparseImage(const ByteStorePtr& source, std::string* error);

}  // namespace fs
}  // namespace peare

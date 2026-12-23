#pragma once

#include "DiscStore.h"

#include <string>

namespace peare {
namespace fs {

ByteStorePtr openCso(const ByteStorePtr& source, std::string* error);

}  // namespace fs
}  // namespace peare

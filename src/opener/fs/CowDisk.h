#pragma once

#include <functional>
#include <string>

#include "DiscStore.h"

namespace peare {
namespace fs {

typedef std::function<ByteStorePtr(const std::string&, std::string*)> CowBackingResolver;

ByteStorePtr openCowDisk(const ByteStorePtr& file, const CowBackingResolver& resolve,
                         std::string* error);

}  // namespace fs
}  // namespace peare

#pragma once

#include <functional>
#include <string>

#include "DiscStore.h"

namespace peare {
namespace fs {

// Resolve a backing filename to its logical disk. The bool requests raw access.
typedef std::function<ByteStorePtr(const std::string&, bool, std::string*)> QedBackingResolver;

ByteStorePtr openQedDisk(const ByteStorePtr& file, const QedBackingResolver& resolve,
                        std::string* error);

}  // namespace fs
}  // namespace peare

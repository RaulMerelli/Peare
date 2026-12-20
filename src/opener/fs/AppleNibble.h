#pragma once

#include "DiscStore.h"

namespace peare {
namespace fs {

// Decode standard 35-track Disk II sectors. Keep the original nibble stream
// separate: nonstandard or protected tracks need not have a sector view.
ByteStorePtr decodeAppleNibble(const ByteStorePtr& image);

}  // namespace fs
}  // namespace peare

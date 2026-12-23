#pragma once

#include "DiscStore.h"

#include <string>

namespace peare {
namespace fs {

bool isBochsSparse(const ByteStorePtr& file);
bool isBochsJournal(const ByteStorePtr& file);
bool isBochsOverlay(const ByteStorePtr& file);
ByteStorePtr openBochsDisk(const ByteStorePtr& file, const ByteStorePtr& parent,
                           std::string* error);

}  // namespace fs
}  // namespace peare

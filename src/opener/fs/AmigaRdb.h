#pragma once

#include "PartitionTable.h"

namespace peare {
namespace fs {

bool hasAmigaRdb(const ByteStorePtr& disk);
bool hasAmigaRdbPrefix(const std::uint8_t* data, std::size_t length);
std::vector<PartitionInfo> readAmigaRdb(const ByteStorePtr& disk);

}  // namespace fs
}  // namespace peare

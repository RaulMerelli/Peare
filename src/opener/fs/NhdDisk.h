#pragma once

#include "DiscStore.h"
#include "PartitionTable.h"
#include <string>

namespace peare {
namespace fs {

struct NhdGeometry {
    std::uint32_t cylinders = 0;
    std::uint32_t heads = 0;
    std::uint32_t sectorsPerTrack = 0;
    std::uint32_t sectorSize = 0;
};

bool hasNhdPrefix(const std::uint8_t* data, std::size_t size);
ByteStorePtr openNhdDisk(const ByteStorePtr& source, NhdGeometry* geometry, std::string* error);
std::vector<PartitionInfo> readNhdPc98Partitions(const ByteStorePtr& disk, const NhdGeometry& geometry,
                                               bool* hasTable, std::string* error);

}  // namespace fs
}  // namespace peare

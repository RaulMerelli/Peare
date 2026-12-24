#pragma once

#include "DiscStore.h"

#include <cstdint>
#include <string>
#include <vector>

namespace peare {
namespace fs {

struct NrgTrack {
    std::uint32_t number = 0;
    std::uint32_t table = 0;
    std::uint32_t mode = 0;
    std::uint32_t sectorSize = 0;
    std::uint64_t offset = 0;
    std::uint64_t length = 0;
    std::uint32_t startLsn = 0;
};

struct NrgCuePoint {
    std::uint8_t type = 0;
    std::uint8_t track = 0;
    std::uint8_t addressControl = 0;
    std::uint8_t reserved = 0;
    std::uint32_t lsn = 0;
};

struct NrgImage {
    bool nero5 = false;
    std::uint32_t sessions = 0;
    std::uint32_t mediaType = 0;
    std::vector<NrgTrack> tracks;
    std::vector<NrgCuePoint> cuePoints;
    std::uint32_t trackTables = 0;
};

bool hasNrgFooter(const IByteStore& source);
bool openNrg(const ByteStorePtr& source, NrgImage* image, std::string* error);

}  // namespace fs
}  // namespace peare

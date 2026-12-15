#include "../../src/opener/compression/Blake3.h"

#include <cstdio>
#include <cstring>
#include <vector>

int main()
{
    // BLAKE3 official test vectors use input[i] = i % 251.
    const struct { unsigned size; const char* hash; } cases[] = {
        {0, "af1349b9f5f9a1a6a0404dea36dcc949"},
        {1, "2d3adedff11b61f14c886e35afa03673"},
        {63, "e9bc37a594daad83be9470df7f7b3798"},
        {64, "4eed7141ea4a5cd4b788606bd23f46e2"},
        {65, "de1e5fa0be70df6d2be8fffd0e99ceaa"},
        {1023, "10108970eeda3eb932baac1428c7a216"},
        {1024, "42214739f095a406f3fc83deb889744a"},
        {1025, "d00278ae47eb27b34faecf67b4fe263f"},
        {2048, "e776b6028c7cd22a4d0ba182a8bf6220"},
        {2049, "5f4d72f40d7a5f82b15ca2b2e44b1de3"},
        {4096, "015094013f57a5277b59d8475c050104"},
        {4097, "9b4052b38f1c5fc8b1f9ff7ac7b27cd2"}
    };
    for (const auto& test : cases) {
        std::vector<std::uint8_t> data(test.size);
        for (unsigned i = 0; i < test.size; ++i) data[i] = std::uint8_t(i % 251);
        const auto digest = peare::blake3_128(data.data(), data.size());
        char hex[33] = {};
        for (unsigned i = 0; i < digest.size(); ++i)
            std::snprintf(hex + i * 2, 3, "%02x", unsigned(digest[i]));
        if (std::strcmp(hex, test.hash)) {
            std::fprintf(stderr, "BLAKE3 vector %u: %s\n", test.size, hex);
            return 1;
        }
    }
    return 0;
}

#pragma once

#include "DiscFileSystem.h"

#include <map>
#include <utility>

namespace peare {
namespace fs {

class LittleFsReader final : public IDiscFileSystem {
public:
    explicit LittleFsReader(ByteStorePtr disc);

    static bool findSuperblock(const std::uint8_t* data, std::size_t size,
                               std::uint32_t* blockSize, std::uint32_t* blockCount);
    static bool findLegacySuperblock(const std::uint8_t* data, std::size_t size,
                                     std::uint32_t* blockSize, std::uint32_t* blockCount);
    static bool findAlternateSuperblock(const ByteStorePtr& disc, std::uint32_t* blockSize,
                                       std::uint32_t* blockCount);
    static const std::size_t MaxBlockSize = 16 * 1024 * 1024;
    std::string friendlyName() const override { return "LittleFS"; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    bool listWithContent(const std::string& path, std::vector<DiscEntry>* entries,
                         std::vector<ByteStorePtr>* contents) const;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Pair {
        Pair() : first(UINT32_MAX), second(UINT32_MAX) {}
        Pair(std::uint32_t a, std::uint32_t b) : first(a), second(b) {}
        std::uint32_t first;
        std::uint32_t second;
    };

    struct Entry {
        unsigned kind = 0;
        std::string name;
        unsigned structure = 0;
        Pair pair;
        std::uint32_t size = 0;
        std::uint64_t inlineOffset = 0;
    };

    struct Directory {
        std::map<unsigned, Entry> entries;
        Pair tail;
        bool split = false;
        std::uint32_t global[3] = {0, 0, 0};
    };

    bool fetch(Pair pair, Directory* dir, bool allEntries = true) const;
    bool fetchBlock(std::uint32_t block, Directory* dir, bool allEntries) const;
    bool readLegacyPair(Pair pair, std::vector<std::uint8_t>* data) const;
    bool legacyDirectory(Pair pair, std::vector<Entry>* entries) const;
    bool legacyMoved(const Entry& entry, bool* moved) const;
    bool directory(Pair pair, std::vector<Entry>* entries) const;
    bool find(const std::string& path, Entry* entry) const;
    ByteStorePtr fileContent(const Entry& entry) const;

    ByteStorePtr disc_;
    std::uint32_t blockSize_ = 0;
    std::uint32_t blockCount_ = 0;
    Pair root_;
    std::uint32_t moveTag_ = 0;
    Pair movePair_;
    bool legacy_ = false;
    bool valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

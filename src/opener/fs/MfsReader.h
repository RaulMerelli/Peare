#pragma once

#include <map>
#include <string>
#include <vector>

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class MfsReader final : public IDiscFileSystem {
public:
    explicit MfsReader(ByteStorePtr image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override { return "Macintosh MFS"; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Fork {
        std::uint16_t first;
        std::uint32_t length;
        std::uint32_t allocated;
    };
    struct Entry {
        Fork data;
        Fork resource;
    };

    bool initialize();
    ByteStorePtr forkStore(const Fork& fork) const;
    std::uint16_t nextBlock(std::uint16_t block) const;

    ByteStorePtr image_;
    std::vector<std::uint8_t> map_;
    std::map<std::string, Entry> entries_;
    std::uint32_t blockSize_ = 0;
    std::uint16_t blockCount_ = 0;
    std::uint16_t firstBlock_ = 0;
    std::uint16_t directoryStart_ = 0;
    std::uint16_t directoryBlocks_ = 0;
    bool valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

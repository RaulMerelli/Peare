#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class Pfs3Reader final : public IDiscFileSystem {
public:
    explicit Pfs3Reader(ByteStorePtr image, std::uint32_t sectorSize = 0);
    static std::uint32_t detectSectorSize(const ByteStorePtr& image);

    std::string friendlyName() const override { return friendly_; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& dirPath) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Anode {
        std::uint32_t clusterSize = 0;
        std::uint32_t block = 0;
        std::uint32_t next = 0;
    };
    struct Object {
        std::uint32_t anode = 0;
        std::uint32_t size = 0;
        std::int8_t type = 0;
        std::string name;
    };

    bool readReserved(std::uint32_t block, std::vector<std::uint8_t>* data) const;
    bool readAnode(std::uint32_t number, Anode* anode) const;
    bool directory(std::uint32_t head, std::vector<Object>* objects) const;
    bool findDirectory(const std::string& path, std::uint32_t* head) const;
    bool findObject(const std::string& path, Object* object) const;
    void parse();

    ByteStorePtr image_;
    bool valid_ = false;
    bool splitAnodes_ = false;
    bool hasSuperIndex_ = false;
    std::uint32_t sectorSize_ = 512;
    std::uint32_t reservedSize_ = 1024;
    std::uint32_t reservedCluster_ = 2;
    std::uint32_t firstReserved_ = 2;
    std::uint32_t lastReserved_ = 0;
    std::uint32_t diskBlocks_ = 0;
    std::uint32_t anodesPerBlock_ = 84;
    std::uint32_t indexesPerBlock_ = 253;
    std::vector<std::uint32_t> anodeIndex_;
    std::vector<std::uint32_t> superIndexBlocks_;
    std::string error_;
    std::string friendly_;
};

}  // namespace fs
}  // namespace peare

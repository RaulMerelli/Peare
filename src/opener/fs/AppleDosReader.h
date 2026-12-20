#pragma once

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class AppleDosReader final : public IDiscFileSystem {
public:
    explicit AppleDosReader(ByteStorePtr image);
    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Sector {
        unsigned track = 0;
        unsigned number = 0;
    };
    struct Node {
        std::string name;
        unsigned type = 0;
        unsigned loadAddress = 0;
        bool locked = false;
        std::vector<Sector> sectors;
        std::uint32_t length = 0;
        std::uint32_t offset = 0;
    };

    bool readSector(unsigned track, unsigned sector, std::uint8_t* dst) const;
    bool catalog(std::vector<Node>* out) const;
    bool fileSectors(const std::uint8_t* entry, Node* out) const;
    bool resolve(const std::string& path, Node* out) const;
    int readNode(const Node& node, std::int64_t pos, std::uint8_t* dst, int count) const;

    ByteStorePtr image_;
    unsigned tracks_ = 0, sectorsPerTrack_ = 0, version_ = 0;
    bool prodosOrder_ = false, valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

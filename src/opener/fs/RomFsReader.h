#pragma once

#include "DiscFileSystem.h"

#include <cstdint>
#include <string>
#include <vector>

namespace peare {
namespace fs {

class RomFsReader final : public IDiscFileSystem {
public:
    explicit RomFsReader(ByteStorePtr image);

    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Node {
        std::uint64_t headerOffset = 0;
        std::uint64_t dataOffset = 0;
        std::uint32_t next = 0;
        std::uint32_t spec = 0;
        std::uint32_t size = 0;
        unsigned type = 0;
        std::string name;
    };

    bool readAt(std::uint64_t offset, std::uint8_t* dst, int count) const;
    bool readNode(std::uint64_t offset, Node* node) const;
    bool resolveLink(const Node& node, Node* target) const;
    bool children(const Node& directory, std::vector<Node>* nodes,
                  const std::string& find, Node* found) const;
    bool resolve(const std::string& path, Node* node) const;
    std::uint32_t read32(const std::uint8_t* data) const;

    ByteStorePtr image_;
    std::uint64_t rootOffset_ = 0;
    std::uint32_t imageSize_ = 0;
    std::string volumeName_;
    bool valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

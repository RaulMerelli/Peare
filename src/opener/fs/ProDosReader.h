#pragma once

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class ProDosReader final : public IDiscFileSystem {
public:
    explicit ProDosReader(ByteStorePtr image);
    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Node {
        std::string name;
        unsigned kind = 0, key = 0, blocks = 0;
        std::uint32_t length = 0;
    };

    bool readBytes(std::uint32_t block, unsigned offset, std::uint8_t* dst, int count) const;
    bool directory(unsigned key, bool root, std::vector<Node>* out) const;
    bool resolve(const std::string& path, Node* out) const;
    bool forks(const Node& node, std::vector<Node>* out) const;
    int readNode(const Node& node, std::int64_t pos, std::uint8_t* dst, int count) const;

    ByteStorePtr image_;
    unsigned blocks_ = 0;
    bool dosOrder_ = false, valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

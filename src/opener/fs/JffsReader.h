#pragma once

#include "DiscFileSystem.h"

#include <map>

namespace peare {
namespace fs {

class JffsReader final : public IDiscFileSystem {
public:
    explicit JffsReader(ByteStorePtr image);

    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);
    std::string friendlyName() const override { return "JFFS"; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

    struct Data {
        std::uint64_t physical = 0;
        std::uint32_t size = 0, checksum = 0;
    };
    struct Extent {
        std::uint64_t offset = 0;
        std::uint32_t start = 0, size = 0;
        Data data;
    };

private:
    struct Inode {
        std::uint32_t parent = 0, mode = 0;
        std::uint64_t size = 0;
        std::string name;
        std::vector<Extent> extents;
        bool deleted = false;
    };

    bool scan();
    bool resolve(const std::string& path, std::uint32_t* ino) const;
    ByteStorePtr image_;
    std::map<std::uint32_t, Inode> inodes_;
    std::map<std::uint32_t, std::map<std::string, std::uint32_t>> children_;
    bool valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

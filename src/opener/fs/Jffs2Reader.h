#pragma once

#include "DiscFileSystem.h"

#include <map>

namespace peare {
namespace fs {

class Jffs2Reader final : public IDiscFileSystem {
public:
    explicit Jffs2Reader(ByteStorePtr image);

    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);
    std::string friendlyName() const override { return "JFFS2"; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

    struct Fragment {
        std::uint32_t offset = 0, size = 0, packedSize = 0, crc = 0;
        std::uint64_t physical = 0;
        std::uint8_t compression = 0;
    };

    struct Extent {
        std::uint32_t begin = 0, end = 0;
        Fragment fragment;
    };

private:
    struct Inode {
        std::uint32_t mode = 0, size = 0;
        std::vector<Extent> extents;
    };
    struct Dirent {
        std::uint32_t version = 0, ino = 0;
    };
    struct Version {
        std::uint32_t number = 0, mode = 0, size = 0;
        Fragment fragment;
    };

    bool scan();
    bool resolve(const std::string& path, std::uint32_t* ino) const;
    ByteStorePtr image_;
    std::map<std::uint32_t, Inode> inodes_;
    std::map<std::uint32_t, std::map<std::string, Dirent>> directories_;
    bool valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

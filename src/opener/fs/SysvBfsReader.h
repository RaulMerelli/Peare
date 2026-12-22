#pragma once

#include "DiscFileSystem.h"

#include <map>
#include <mutex>

namespace peare {
namespace fs {

class SysvBfsReader final : public IDiscFileSystem {
public:
    explicit SysvBfsReader(ByteStorePtr image);

    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    bool validateRoot() const;
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Inode {
        std::uint32_t start = 0;
        std::uint32_t end = 0;
        std::uint32_t size = 0;
        std::uint32_t type = 0;
    };

    bool readInode(std::uint16_t number, Inode* inode) const;
    void loadRoot() const;
    std::uint16_t read16(const std::uint8_t* data) const;
    std::uint32_t read32(const std::uint8_t* data) const;

    ByteStorePtr image_;
    std::uint32_t dataStart_ = 0;
    std::uint32_t imageEnd_ = 0;
    std::uint32_t lastInode_ = 0;
    bool bigEndian_ = false;
    bool valid_ = false;
    std::string volumeName_;
    std::string error_;
    mutable std::once_flag rootOnce_;
    mutable bool rootValid_ = false;
    mutable std::vector<DiscEntry> entries_;
    mutable std::map<std::string, Inode> files_;
};

}  // namespace fs
}  // namespace peare

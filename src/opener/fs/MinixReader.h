#pragma once

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class MinixReader final : public IDiscFileSystem {
public:
    explicit MinixReader(ByteStorePtr image);
    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Inode {
        std::uint32_t mode = 0, size = 0, zones[10] = {};
    };
    bool inode(std::uint32_t number, Inode* out) const;
    bool entries(const Inode& dir, std::vector<DiscEntry>* out,
                 const std::string& find, std::uint32_t* number) const;
    bool resolve(const std::string& path, Inode* out) const;
    bool zoneAt(const Inode& node, std::uint64_t index, std::uint32_t* zone) const;
    int readNode(const Inode& node, std::uint64_t pos, std::uint8_t* dst, int count) const;
    bool readAt(std::uint64_t pos, std::uint8_t* dst, int count) const;
    std::uint16_t u16(const std::uint8_t* p) const;
    std::uint32_t u32(const std::uint8_t* p) const;

    ByteStorePtr image_;
    std::uint64_t inodeStart_ = 0, zoneSize_ = 0;
    std::uint32_t inodeCount_ = 0, zoneCount_ = 0, firstZone_ = 0;
    unsigned version_ = 0, blockSize_ = 0, nameSize_ = 0;
    bool bigEndian_ = false, valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

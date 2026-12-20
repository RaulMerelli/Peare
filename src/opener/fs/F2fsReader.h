#pragma once

#include "DiscFileSystem.h"

#include <map>

namespace peare {
namespace fs {

class F2fsReader final : public IDiscFileSystem, public std::enable_shared_from_this<F2fsReader> {
public:
    explicit F2fsReader(ByteStorePtr image, std::vector<ByteStorePtr> devices = {});
    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override { return "F2FS"; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Inode {
        std::uint8_t block[4096];
        std::uint32_t nid = 0;
        std::uint64_t size = 0;
        unsigned mode = 0, inlineFlags = 0, advise = 0;
        unsigned extra = 0, xattr = 0, addresses = 0;
    };
    bool readBlock(std::uint32_t block, std::uint8_t* out) const;
    bool readData(std::uint32_t block, unsigned offset, std::uint8_t* out, int count) const;
    bool node(std::uint32_t nid, std::uint32_t owner, std::uint8_t* out) const;
    bool inode(std::uint32_t nid, Inode* out) const;
    bool address(const Inode& inode, std::uint64_t index, std::uint32_t* block,
                 std::uint64_t* next = nullptr) const;
    bool entries(const Inode& dir, std::vector<DiscEntry>* out, const std::string* find,
                 std::uint32_t* nid) const;
    bool resolve(const std::string& path, Inode* out) const;
    int readNode(const Inode& inode, std::uint64_t pos, std::uint8_t* dst, int count) const;

    ByteStorePtr image_;
    struct Device {
        std::uint64_t start, end;
        ByteStorePtr store;
    };
    std::vector<Device> devices_;
    std::vector<std::uint8_t> natBitmap_;
    std::map<std::uint32_t, std::uint32_t> journal_;
    std::uint32_t root_ = 0, natStart_ = 0, mainStart_ = 0;
    std::uint64_t blocks_ = 0;
    unsigned features_ = 0;
    bool valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

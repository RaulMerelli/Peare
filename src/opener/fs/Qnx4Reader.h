#pragma once

#include "DiscFileSystem.h"

#include <map>
#include <mutex>

namespace peare {
namespace fs {

class Qnx4Reader final : public IDiscFileSystem {
public:
    explicit Qnx4Reader(ByteStorePtr image);

    static bool hasPrefix(const std::uint8_t* data, std::size_t size);
    static bool hasHeader(const ByteStorePtr& image);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    bool validateRoot() const;
    bool validateDirectory(const std::string& path) const;
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Extent {
        std::uint32_t block;
        std::uint32_t count;
    };
    struct Inode {
        std::uint32_t size = 0;
        std::uint32_t first = 0;
        std::uint32_t count = 0;
        std::uint32_t overflow = 0;
        std::uint16_t extents = 0;
        std::uint16_t mode = 0;
    };
    struct Item {
        std::string name;
        Inode inode;
    };

    bool parseInode(const std::uint8_t* data, Inode* inode) const;
    bool extents(const Inode& inode, std::vector<Extent>* result) const;
    ByteStorePtr content(const Inode& inode) const;
    bool loadLongNames() const;
    bool readDirectory(const Inode& inode, std::vector<Item>* items) const;
    std::shared_ptr<const std::vector<Item>> directory(const Inode& inode) const;
    bool resolve(const std::string& path, Inode* inode) const;
    bool linkedInode(std::uint32_t block, std::uint8_t slot, Inode* inode) const;

    ByteStorePtr image_;
    Inode root_;
    std::vector<Extent> inodeTable_;
    mutable std::once_flag longNamesOnce_;
    mutable bool longNamesValid_ = false;
    mutable std::vector<Extent> longNames_;
    std::string label_;
    std::string error_;
    bool valid_ = false;
    mutable std::mutex cacheMutex_;
    mutable std::map<std::uint32_t, std::shared_ptr<const std::vector<Item>>> directories_;
};

}  // namespace fs
}  // namespace peare

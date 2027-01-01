#pragma once

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class Jfs2Reader final : public IDiscFileSystem {
public:
    struct Extent {
        std::uint64_t logical;
        std::uint64_t physical;
        std::uint32_t blocks;
        bool zero;
    };

    explicit Jfs2Reader(ByteStorePtr volume);

    std::string friendlyName() const override { return "AIX JFS2"; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Inode {
        bool valid = false;
        std::uint64_t number = 0;
        std::uint64_t size = 0;
        std::uint64_t blocks = 0;
        std::uint32_t mode = 0;
        std::uint32_t links = 0;
        std::vector<std::uint8_t> bytes;
    };
    struct Entry {
        std::uint64_t inode = 0;
        std::string name;
    };

    void parse();
    bool loadInodeMap();
    bool mapBlock(const std::vector<Extent>& extents, std::uint64_t logical,
                  std::uint64_t* physical) const;
    Inode readInode(std::uint64_t number) const;
    std::vector<Extent> readExtents(const Inode& inode) const;
    bool walkExtentTree(const std::vector<std::uint8_t>& node, bool root, int depth,
                        std::set<std::uint64_t>* visited,
                        std::vector<Extent>* extents) const;
    bool walkDirectory(const std::vector<std::uint8_t>& node, bool root, int depth,
                       std::set<std::uint64_t>* visited,
                       std::vector<Entry>* entries) const;
    std::vector<Entry> directory(const Inode& inode) const;
    bool resolve(const std::string& path, Inode* inode) const;
    std::int64_t blockOffset(std::uint64_t block) const;

    ByteStorePtr volume_;
    bool valid_ = false;
    std::string error_;
    std::uint32_t blockSize_ = 0;
    std::uint64_t volumeBytes_ = 0;
    std::uint64_t aggregateInodeTableOffset_ = 0;
    std::vector<Extent> inodeMap_;
};

}  // namespace fs
}  // namespace peare

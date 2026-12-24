#pragma once

#include "DiscFileSystem.h"

#include <map>
#include <string>
#include <vector>

namespace peare {
namespace fs {

class BeFsReader final : public IDiscFileSystem {
public:
    explicit BeFsReader(ByteStorePtr image);

    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Run {
        std::uint32_t group = 0;
        std::uint16_t start = 0;
        std::uint16_t length = 0;
    };
    struct Inode {
        std::uint64_t block = 0;
        std::uint32_t mode = 0;
        std::uint64_t size = 0;
        bool inlineSymlink = false;
        std::vector<std::uint8_t> inlineData;
        std::vector<Run> runs;
    };

    bool readRun(const std::uint8_t* data, Run* run) const;
    std::uint16_t read16(const std::uint8_t* data) const;
    std::uint32_t read32(const std::uint8_t* data) const;
    std::uint64_t read64(const std::uint8_t* data) const;
    bool runOffset(const Run& run, std::uint64_t* offset) const;
    bool readInode(std::uint64_t block, Inode* inode) const;
    bool readStream(const Inode& inode, std::uint64_t offset, std::uint8_t* data,
                    std::size_t length) const;
    bool streamRuns(const std::uint8_t* inodeData, std::uint64_t size,
                    std::vector<Run>* runs) const;
    bool directory(const Inode& inode, std::vector<DiscEntry>* entries,
                   std::map<std::string, std::uint64_t>* children) const;
    bool findDirectory(const std::string& path, Inode* inode) const;
    bool findFile(const std::string& path, Inode* inode) const;
    void parse();

    ByteStorePtr image_;
    bool valid_ = false;
    std::uint32_t blockSize_ = 0;
    std::uint32_t blockShift_ = 0;
    std::uint32_t allocationGroupShift_ = 0;
    std::uint32_t allocationGroups_ = 0;
    std::uint64_t blockCount_ = 0;
    std::uint64_t rootBlock_ = 0;
    std::uint64_t superOffset_ = 0;
    bool bigEndian_ = false;
    std::string volumeName_;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

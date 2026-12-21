#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class HfsReader final : public IDiscFileSystem {
public:
    explicit HfsReader(ByteStorePtr image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override { return "Macintosh HFS"; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Extent {
        std::uint16_t start;
        std::uint16_t count;
    };
    struct Fork {
        std::uint32_t length;
        std::vector<Extent> extents;
    };
    struct Entry {
        std::string name;
        std::uint32_t id;
        bool directory;
        Fork data;
        Fork resource;
    };

    bool initialize();
    bool loadChildren(std::uint32_t parent) const;
    bool child(std::uint32_t parent, const std::string& name, Entry* result) const;
    bool readChildren(std::uint32_t parent, std::vector<Entry>* result) const;
    bool resolve(const std::string& path, Entry* result, int* fork) const;
    ByteStorePtr forkStore(const Fork& fork, std::uint32_t id, bool resource) const;
    bool overflow(std::uint32_t id, bool resource, std::uint16_t block,
                  std::vector<Extent>* extents) const;
    bool firstNode(const ByteStorePtr& tree, std::uint32_t id, bool resource,
                   std::uint16_t block, bool catalog, std::uint32_t* node) const;
    bool readNode(const ByteStorePtr& tree, std::uint32_t number,
                  std::vector<std::uint8_t>* data) const;
    Fork readFork(const std::uint8_t* data, std::size_t lengthOffset,
                  std::size_t extentOffset) const;

    ByteStorePtr image_;
    ByteStorePtr catalog_;
    ByteStorePtr overflow_;
    std::uint32_t blockSize_ = 0;
    std::uint32_t blockCount_ = 0;
    std::uint32_t firstBlock_ = 0;
    mutable std::mutex cacheMutex_;
    mutable std::map<std::uint32_t, std::map<std::string, Entry> > directoryCache_;
    bool valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class AmigaSfsReader final : public IDiscFileSystem {
public:
    explicit AmigaSfsReader(ByteStorePtr image);
    static std::uint32_t detectBlockSize(const ByteStorePtr& image);

    std::string friendlyName() const override { return friendly_; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& dirPath) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Object {
        std::uint32_t node = 0;
        std::uint32_t data = 0;
        std::uint64_t size = 0;
        std::uint32_t firstDirectoryBlock = 0;
        std::uint8_t bits = 0;
        std::string name;
    };
    struct Extent {
        std::uint32_t next = 0;
        std::uint32_t previous = 0;
        std::uint32_t blocks = 0;
    };

    bool readBlock(std::uint32_t block, std::vector<std::uint8_t>* data) const;
    bool readMetadata(std::uint32_t block, const char* id,
                      std::vector<std::uint8_t>* data) const;
    bool readObject(std::uint32_t container, std::size_t offset, Object* object,
                    std::size_t* recordLength) const;
    bool directory(const Object& dir, std::vector<Object>* entries) const;
    bool findDirectory(const std::string& path, Object* dir) const;
    bool findObject(const std::string& path, Object* object) const;
    bool loadExtents() const;
    void parse();

    ByteStorePtr image_;
    bool valid_ = false;
    bool sfs2_ = false;
    bool caseSensitive_ = false;
    std::uint32_t blockSize_ = 0;
    std::uint32_t totalBlocks_ = 0;
    std::uint32_t rootContainer_ = 0;
    std::uint32_t extentRoot_ = 0;
    Object root_;
    mutable bool extentsLoaded_ = false;
    mutable bool extentsValid_ = false;
    mutable std::map<std::uint32_t, Extent> extents_;
    std::string error_;
    std::string friendly_;
};

}  // namespace fs
}  // namespace peare

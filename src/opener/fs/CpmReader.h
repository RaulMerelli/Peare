#pragma once

#include "DiscFileSystem.h"

#include <map>

namespace peare {
namespace fs {

class CpmReader final : public IDiscFileSystem {
public:
    CpmReader(ByteStorePtr image, const std::string& name);
    static bool hasHeader(const ByteStorePtr& image);
    static bool hasImage(const std::uint8_t* data, std::size_t size);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size, std::int64_t imageSize);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct File {
        std::string name;
        unsigned user = 0;
        std::int64_t length = 0;
        std::map<unsigned, std::vector<unsigned>> extents;
    };

    bool parse(const ByteStorePtr& blocks, bool large, std::vector<File>* files) const;
    ByteStorePtr blocks_;
    std::vector<File> files_;
    std::string error_;
    bool large_ = false, valid_ = false;
};

}  // namespace fs
}  // namespace peare

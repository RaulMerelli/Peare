#pragma once

#include "DiscFileSystem.h"

#include <map>

namespace peare {
namespace fs {

class SpiffsReader final : public IDiscFileSystem {
public:
    explicit SpiffsReader(ByteStorePtr image);

    static bool detect(const ByteStorePtr& image);
    std::string friendlyName() const override { return "SPIFFS"; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct File {
        std::uint32_t size = 0;
        std::uint16_t id = 0;
        std::vector<std::uint32_t> pages;
    };

    struct Geometry {
        std::uint32_t page = 0;
        std::uint32_t block = 0;
        bool bigEndian = false;
        bool magic = false;
    };

    bool parseGeometry(const Geometry& geometry, std::map<std::string, File>* files) const;
    bool findGeometry(Geometry* geometry, std::map<std::string, File>* files) const;
    bool parse();
    ByteStorePtr image_;
    std::map<std::string, File> files_;
    std::uint32_t pageSize_ = 0;
    bool bigEndian_ = false;
    bool valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

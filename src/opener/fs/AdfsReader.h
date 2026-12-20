#pragma once

#include "DiscFileSystem.h"

#include <map>

namespace peare {
namespace fs {

class AdfsReader final : public IDiscFileSystem {
public:
    explicit AdfsReader(ByteStorePtr image);
    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Entry {
        std::string name;
        std::uint32_t address, length;
        bool directory;
    };
    struct Fragment {
        std::uint64_t offset, length;
        unsigned zone;
    };

    bool initNew(std::int64_t base, std::int64_t record);
    bool initOld();
    bool readDirectory(std::uint32_t address, std::vector<Entry>* entries) const;
    bool resolve(const std::string& path, Entry* entry) const;
    ByteStorePtr object(std::uint32_t address, std::uint64_t length) const;
    bool indexMap(const std::vector<std::uint8_t>& map, unsigned zones, unsigned sector);

    ByteStorePtr image_;
    std::map<std::uint32_t, std::vector<Fragment>> fragments_;
    std::uint64_t discSize_ = 0, bootMap_ = 0, base_ = 0;
    std::uint32_t root_ = 0;
    unsigned sector_ = 256, idBits_ = 0, mapShift_ = 0, zones_ = 0, spare_ = 0;
    unsigned directorySize_ = 0;
    bool newMap_ = false, big_ = false, interleaved_ = false, valid_ = false;
    std::string label_, error_;
};

}  // namespace fs
}  // namespace peare

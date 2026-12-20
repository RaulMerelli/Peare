#pragma once

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class AcornDfsReader final : public IDiscFileSystem {
public:
    explicit AcornDfsReader(ByteStorePtr image, bool watford = false);
    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);
    static bool hasWatfordHeader(const ByteStorePtr& image);
    static bool hasWatfordPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct File {
        std::string directory;
        std::string name;
        std::uint32_t length = 0;
        unsigned startSector = 0;
    };
    struct Side {
        std::vector<File> files;
        unsigned sectorCount = 0;
        unsigned number = 0;
    };

    bool parseCatalog(unsigned side, bool doubleSided, bool interleaved,
                      unsigned expectedSectors, Side* out) const;
    std::uint64_t sectorOffset(unsigned side, unsigned sector) const;
    bool readSector(unsigned side, unsigned sector, std::uint8_t* dst) const;
    int readFile(const File& file, unsigned side, std::int64_t pos,
                 std::uint8_t* dst, int count) const;
    bool resolve(const std::string& path, unsigned* side, File* file) const;

    ByteStorePtr image_;
    Side sides_[2];
    unsigned sideCount_ = 0;
    bool watford_ = false;
    bool doubleSided_ = false, interleaved_ = false, valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

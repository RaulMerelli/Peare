#pragma once

#include "DiscFileSystem.h"

#include <map>
#include <set>
#include <string>
#include <vector>

namespace peare {
namespace fs {

class ReFsReader final : public IDiscFileSystem {
public:
    explicit ReFsReader(ByteStorePtr image);

    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Row {
        std::vector<std::uint8_t> key;
        std::vector<std::uint8_t> value;
    };
    struct Extent {
        std::uint64_t fileCluster;
        std::uint64_t volumeCluster;
        std::uint32_t count;
        bool hole;
    };
    struct Entry {
        std::string name;
        bool directory;
        std::uint64_t oid;
        std::uint64_t ordinal;
        std::uint64_t homeOid;
        std::uint64_t size;
        std::vector<std::uint8_t> value;
    };

    std::uint16_t u16(const std::uint8_t* p) const;
    std::uint32_t u32(const std::uint8_t* p) const;
    std::uint64_t u64(const std::uint8_t* p) const;
    bool readCluster(std::uint64_t lcn, std::vector<std::uint8_t>* data) const;
    bool translate(std::uint64_t vlcn, std::uint64_t* plcn) const;
    bool walkTree(const std::vector<std::uint64_t>& roots, bool physical,
                  std::vector<Row>* rows, std::set<std::uint64_t>* visited,
                  unsigned depth) const;
    bool objectRows(std::uint64_t oid, std::vector<Row>* rows) const;
    bool inlineRows(const std::vector<std::uint8_t>& value,
                    std::vector<Row>* rows) const;
    bool streamExtents(const std::vector<std::uint8_t>& value,
                       std::vector<Extent>* extents, std::uint64_t* size) const;
    bool extentNode(const std::vector<std::uint8_t>& bytes, std::size_t base,
                    std::vector<Extent>* extents, std::set<std::uint64_t>* visited,
                    unsigned depth) const;
    bool directoryEntries(std::uint64_t oid, std::vector<Entry>* entries) const;
    bool findDirectory(const std::string& path, std::uint64_t* oid) const;
    bool findFile(const std::string& path, Entry* entry) const;
    std::vector<std::string> pathParts(const std::string& path) const;
    void parse();

    ByteStorePtr image_;
    bool valid_ = false;
    std::uint32_t clusterSize_ = 0;
    std::uint32_t clustersPerContainer_ = 0;
    std::uint64_t volumeClusters_ = 0;
    std::uint16_t majorVersion_ = 0;
    std::uint16_t minorVersion_ = 0;
    std::map<std::uint64_t, std::uint64_t> containers_;
    std::map<std::uint64_t, std::vector<std::uint64_t> > objects_;
    std::uint64_t rootOid_ = 0x600;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

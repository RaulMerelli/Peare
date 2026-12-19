#pragma once

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class ErofsVolumeStore final : public IByteStore {
public:
    ErofsVolumeStore(ByteStorePtr primary, std::vector<ByteStorePtr> devices)
        : primary_(std::move(primary)), devices_(std::move(devices)) {}
    std::int64_t capacity() const override { return primary_ ? primary_->capacity() : 0; }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        return primary_ ? primary_->read(pos, dst, count) : 0;
    }
    const std::vector<ByteStorePtr>& devices() const { return devices_; }
private:
    ByteStorePtr primary_;
    std::vector<ByteStorePtr> devices_;
};

class ErofsReader final : public IDiscFileSystem {
public:
    explicit ErofsReader(ByteStorePtr image, std::vector<ByteStorePtr> devices = {});
    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override { return "EROFS"; }
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Inode {
        std::uint64_t nid = 0, pos = 0, size = 0, data = 0, end = 0;
        unsigned mode = 0, layout = 0;
        bool metabox = false;
    };
    bool inode(std::uint64_t nid, Inode* out) const;
    bool readMetadata(bool metabox, std::uint64_t pos, std::uint8_t* dst, int count) const;
    bool readData(unsigned device, std::uint64_t pos, std::uint8_t* dst, int count) const;
    bool resolve(const std::string& path, Inode* out) const;
    bool entries(const Inode& dir, std::vector<DiscEntry>* out,
                 const std::string& find, std::uint64_t* nid, bool firstBlockOnly = false) const;
    ByteStorePtr contents(const Inode& node, unsigned depth) const;
    int readNode(const Inode& node, std::uint64_t offset, std::uint8_t* dst,
                 int count, unsigned depth) const;
    bool readCompressed(const Inode& node, std::uint64_t offset, std::uint8_t* dst,
                        int count, unsigned depth) const;
    bool readExtents(const Inode& node, std::uint64_t headerPos, const std::uint8_t* header,
                     std::uint64_t offset, std::uint8_t* dst, int count, unsigned depth) const;

    ByteStorePtr image_, metabox_;
    struct Device {
        ByteStorePtr store;
        std::uint64_t start = 0, size = 0;
    };
    std::vector<Device> devices_;
    std::uint64_t root_ = 0, meta_ = 0, packed_ = 0;
    unsigned blockBits_ = 0, dirBits_ = 0, features_ = 0;
    bool valid_ = false;
    std::string error_;
};

}  // namespace fs
}  // namespace peare

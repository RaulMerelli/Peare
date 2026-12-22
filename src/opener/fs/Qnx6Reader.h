#pragma once

#include "DiscFileSystem.h"

#include <array>
#include <map>
#include <mutex>

namespace peare {
namespace fs {

class Qnx6Reader final : public IDiscFileSystem {
public:
    explicit Qnx6Reader(ByteStorePtr image);

    static bool hasPrefix(const std::uint8_t* data, std::size_t size);
    static bool hasHeader(const ByteStorePtr& image);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    bool validateDirectory(const std::string& path) const;
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct Node {
        std::uint64_t size = 0;
        std::array<std::uint32_t, 16> pointers{};
        std::uint8_t levels = 0;
        std::uint16_t mode = 0;
    };
    struct Item {
        std::string name;
        std::uint32_t number = 0;
        Node node;
    };
    class FileStore;

    std::uint16_t u16(const std::uint8_t* p) const;
    std::uint32_t u32(const std::uint8_t* p) const;
    std::uint64_t u64(const std::uint8_t* p) const;
    bool readNode(std::uint32_t number, Node* node) const;
    bool validNode(const Node& node) const;
    ByteStorePtr content(const Node& node, bool sparse) const;
    bool readDirectory(const Node& node, std::vector<Item>* items) const;
    std::shared_ptr<const std::vector<Item>> directory(std::uint32_t number,
                                                      const Node& node) const;
    bool resolve(const std::string& path, std::uint32_t* number, Node* node) const;

    ByteStorePtr image_;
    ByteStorePtr inodes_;
    ByteStorePtr longNames_;
    Node root_;
    std::uint32_t blockSize_ = 0;
    std::uint32_t blockCount_ = 0;
    std::uint32_t inodeCount_ = 0;
    std::int64_t dataOffset_ = 0;
    bool bigEndian_ = false;
    bool mmi_ = false;
    bool valid_ = false;
    std::string error_;
    mutable std::mutex cacheMutex_;
    mutable std::map<std::uint32_t, std::shared_ptr<const std::vector<Item>>> directories_;
};

}  // namespace fs
}  // namespace peare

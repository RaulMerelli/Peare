#pragma once

#include "DiscFileSystem.h"

namespace peare {
namespace fs {

class PascalReader final : public IDiscFileSystem {
public:
    explicit PascalReader(ByteStorePtr image);
    static bool hasHeader(const ByteStorePtr& image);
    static bool hasPrefix(const std::uint8_t* data, std::size_t size);

    std::string friendlyName() const override;
    bool valid() const override { return valid_; }
    std::string error() const override { return error_; }
    std::vector<DiscEntry> list(const std::string& path) const override;
    ByteStorePtr openFile(const std::string& path) const override;

private:
    struct File {
        std::string name;
        unsigned start = 0;
        std::int64_t length = 0;
    };

    ByteStorePtr blocks_;
    std::vector<File> files_;
    std::string volume_, error_;
    bool dosOrder_ = false, valid_ = false;
};

}  // namespace fs
}  // namespace peare

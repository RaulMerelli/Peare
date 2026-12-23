#include "HdxDisk.h"

#include <array>
#include <limits>

namespace peare {
namespace fs {
namespace {

const std::uint8_t kSignature[] = {0x59, 0x54, 0x44, 0x44, 0x20, 0xa8, 0x78, 0xd7};
const std::int64_t kHeaderSize = 40;

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
           (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}

std::uint64_t le64(const std::uint8_t* p) {
    return std::uint64_t(le32(p)) | (std::uint64_t(le32(p + 4)) << 32);
}

}  // namespace

bool hasHdxPrefix(const std::uint8_t* data, std::size_t size) {
    return data && size >= sizeof(kSignature) && std::memcmp(data, kSignature, sizeof(kSignature)) == 0;
}

ByteStorePtr openHdxDisk(const ByteStorePtr& source, std::string* error) {
    const auto fail = [error](const char* message) -> ByteStorePtr {
        if (error) *error = message;
        return nullptr;
    };
    if (error) error->clear();
    std::array<std::uint8_t, kHeaderSize> header;
    if (!source || !source->readExactlyChecked(0, header.data(), int(header.size())) ||
        !hasHdxPrefix(header.data(), header.size())) return fail("Invalid HDX header");
    const std::uint64_t declared = le64(header.data() + 8);
    const std::uint32_t sector = le32(header.data() + 16);
    const std::uint32_t spt = le32(header.data() + 20);
    const std::uint32_t heads = le32(header.data() + 24);
    const std::uint32_t cylinders = le32(header.data() + 28);
    if (sector != 512 || !spt || spt > 65536 || !heads || heads > 256 ||
        !cylinders || cylinders > 65536) return fail("Invalid HDX geometry");
    const std::uint64_t sectors = std::uint64_t(spt) * heads * cylinders;
    if (sectors > std::numeric_limits<std::uint32_t>::max()) return fail("Invalid HDX geometry");
    const std::uint64_t geometry = sectors * sector;
    const std::uint64_t size = declared ? declared : geometry;
    const std::uint64_t available = source->capacity() >= kHeaderSize
        ? std::uint64_t(source->capacity() - kHeaderSize) : 0;
    if (geometry > available || !size || size % sector || size > available)
        return fail("Truncated or invalid HDX payload");
    return std::make_shared<SubStore>(source, kHeaderSize, std::int64_t(size));
}

}  // namespace fs
}  // namespace peare

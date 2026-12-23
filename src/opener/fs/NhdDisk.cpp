#include "NhdDisk.h"

#include <QByteArray>
#include <QTextCodec>
#include <algorithm>
#include <array>
#include <cstring>

namespace peare {
namespace fs {
namespace {

const std::size_t kHeaderSize = 0x120;

std::uint16_t le16(const std::uint8_t* p) {
    return std::uint16_t(p[0]) | (std::uint16_t(p[1]) << 8);
}

std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(le16(p)) | (std::uint32_t(le16(p + 2)) << 16);
}

std::string partitionName(const std::uint8_t* p) {
    int size = 0;
    while (size < 16 && p[size]) ++size;
    while (size && p[size - 1] == ' ') --size;
    if (!size) return "PC-98";
    QTextCodec* codec = QTextCodec::codecForName("Shift-JIS");
    const QByteArray bytes(reinterpret_cast<const char*>(p), size);
    return codec ? codec->toUnicode(bytes).toUtf8().toStdString()
                 : QString::fromLatin1(bytes).toUtf8().toStdString();
}

}  // namespace

bool hasNhdPrefix(const std::uint8_t* data, std::size_t size) {
    return data && size >= 15 && std::memcmp(data, "T98HDDIMAGE.R0", 15) == 0;
}

ByteStorePtr openNhdDisk(const ByteStorePtr& source, NhdGeometry* geometry, std::string* error) {
    const auto fail = [error](const char* message) -> ByteStorePtr {
        if (error) *error = message;
        return nullptr;
    };
    if (error) error->clear();
    std::array<std::uint8_t, kHeaderSize> header;
    if (!source || !source->readExactlyChecked(0, header.data(), int(header.size())) ||
        !hasNhdPrefix(header.data(), header.size())) return fail("Invalid NHD header");
    const std::uint32_t base = le32(header.data() + 0x110);
    NhdGeometry g;
    g.cylinders = le32(header.data() + 0x114);
    g.heads = le16(header.data() + 0x118);
    g.sectorsPerTrack = le16(header.data() + 0x11a);
    g.sectorSize = le16(header.data() + 0x11c);
    if (base < kHeaderSize || base > source->capacity() || !g.cylinders || !g.heads ||
        !g.sectorsPerTrack || g.sectorSize < 256 || g.sectorSize > 4096 ||
        (g.sectorSize & (g.sectorSize - 1))) return fail("Invalid NHD geometry");
    const std::uint64_t available = std::uint64_t(source->capacity() - base);
    const std::uint64_t perCylinder = std::uint64_t(g.heads) * g.sectorsPerTrack * g.sectorSize;
    if (g.cylinders > available / perCylinder) return fail("Truncated NHD payload");
    const std::uint64_t length = perCylinder * g.cylinders;
    if (geometry) *geometry = g;
    return std::make_shared<SubStore>(source, base, std::int64_t(length));
}

std::vector<PartitionInfo> readNhdPc98Partitions(const ByteStorePtr& disk, const NhdGeometry& g,
                                               bool* hasTable, std::string* error) {
    if (hasTable) *hasTable = false;
    if (error) error->clear();
    std::array<std::uint8_t, 4608> sectors;
    if (!disk || g.sectorSize < 256 || g.sectorSize > 4096 || !g.heads || !g.sectorsPerTrack ||
        !disk->readExactlyChecked(0, sectors.data(), int(std::max(1024u, g.sectorSize + 512u))) ||
        (std::memcmp(sectors.data() + 4, "IPL1", 4) != 0 &&
         std::memcmp(sectors.data() + 4, "Linux 98", 8) != 0 &&
         std::memcmp(sectors.data() + 4, "GRUB/98 ", 8) != 0) ||
        !((sectors[510] == 0x55 && sectors[511] == 0xaa) ||
          (sectors[g.sectorSize - 2] == 0x55 && sectors[g.sectorSize - 1] == 0xaa) ||
          (g.sectorSize == 256 && sectors[254] == 0x55 && sectors[255] == 0xaa))) return {};
    if (hasTable) *hasTable = true;
    const auto invalid = [error]() -> std::vector<PartitionInfo> {
        if (error) *error = "Invalid PC-98 partition table";
        return {};
    };
    const std::uint64_t cylinderSize = std::uint64_t(g.heads) * g.sectorsPerTrack;
    const auto lba = [&g, cylinderSize](const std::uint8_t* p) -> std::uint64_t {
        return std::uint64_t(le16(p + 2)) * cylinderSize +
               std::uint64_t(p[1]) * g.sectorsPerTrack + p[0];
    };
    const std::uint64_t total = std::uint64_t(disk->capacity()) / g.sectorSize;
    const auto parse = [&](std::size_t offset, std::size_t count, std::vector<PartitionInfo>* result) {
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint8_t* entry = sectors.data() + offset + i * 32;
            if (std::all_of(entry, entry + 16, [](std::uint8_t b) { return b == 0; })) continue;
            if (entry[8] >= g.sectorsPerTrack || entry[9] >= g.heads ||
                entry[12] >= g.sectorsPerTrack || entry[13] >= g.heads) return false;
            const std::uint64_t first = lba(entry + 8);
            // A zero head and sector at the end denotes the entire final cylinder.
            const std::uint64_t last = entry[12] == 0 && entry[13] == 0
                ? (std::uint64_t(le16(entry + 14)) + 1) * cylinderSize - 1 : lba(entry + 12);
            if (first < (offset + count * 32 + g.sectorSize - 1) / g.sectorSize ||
                last < first || last >= total) return false;
            PartitionInfo part;
            part.offset = std::int64_t(first * g.sectorSize);
            part.length = std::int64_t((last - first + 1) * g.sectorSize);
            part.typeName = partitionName(entry + 16);
            for (const PartitionInfo& other : *result)
                if (part.offset < other.offset + other.length && other.offset < part.offset + part.length)
                    return false;
            result->push_back(part);
        }
        return true;
    };
    std::vector<PartitionInfo> result;
    if (g.sectorSize == 256 && sectors[254] == 0x55 && sectors[255] == 0xaa) {
        if (parse(256, 8, &result) && !result.empty()) return result;
        result.clear();
    }
    const std::size_t tableOffset = std::max(512u, g.sectorSize);
    if (parse(tableOffset, 16, &result))
        return result;
    return invalid();
}

}  // namespace fs
}  // namespace peare

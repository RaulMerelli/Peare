#include "ParallelsDisk.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <vector>
namespace peare {
namespace fs {
namespace {
static std::uint32_t le32(const std::uint8_t* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) |
           (std::uint32_t(p[3]) << 24);
}
static std::uint64_t le64(const std::uint8_t* p) {
    return std::uint64_t(le32(p)) | (std::uint64_t(le32(p + 4)) << 32);
}
class ParallelsStore final : public IByteStore {
public:
    ParallelsStore(ByteStorePtr f, std::uint64_t sectors, std::uint32_t tracks,
                   std::vector<std::uint32_t> bat, bool ext, bool empty)
        : f_(std::move(f)), size_(sectors * 512ULL), cluster_(std::uint64_t(tracks) * 512ULL),
          bat_(std::move(bat)), ext_(ext), empty_(empty) {}
    std::int64_t capacity() const override {
        return size_ > std::uint64_t(std::numeric_limits<std::int64_t>::max())
                   ? 0
                   : std::int64_t(size_);
    }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!f_ || pos < 0 || count <= 0 || std::uint64_t(pos) >= size_) return 0;
        int want = int(std::min<std::uint64_t>(count, size_ - std::uint64_t(pos))), done = 0;
        if (empty_) {
            std::memset(dst, 0, want);
            return want;
        }
        while (done < want) {
            std::uint64_t at = std::uint64_t(pos) + done, idx = at / cluster_, in = at % cluster_;
            int n = int(std::min<std::uint64_t>(want - done, cluster_ - in));
            if (idx >= bat_.size() || bat_[idx] == 0)
                std::memset(dst + done, 0, n);
            else {
                std::uint64_t base =
                    ext_ ? std::uint64_t(bat_[idx]) * cluster_ : std::uint64_t(bat_[idx]) * 512ULL;
                int got = f_->read(std::int64_t(base + in), dst + done, n);
                got = std::max(0, std::min(got, n));
                if (got < n) std::memset(dst + done + got, 0, n - got);
            }
            done += n;
        }
        return done;
    }

private:
    ByteStorePtr f_;
    std::uint64_t size_, cluster_;
    std::vector<std::uint32_t> bat_;
    bool ext_, empty_;
};
} // namespace
ByteStorePtr openParallelsDisk(const ByteStorePtr& file, std::string* error) {
    if (!file || file->capacity() < 64) {
        if (error) *error = "Parallels header is truncated";
        return {};
    }
    auto h = file->readRange(0, 64);
    const bool classic = std::memcmp(h.data(), "WithoutFreeSpace", 16) == 0,
               ext = std::memcmp(h.data(), "WithouFreSpacExt", 16) == 0;
    if (!classic && !ext) {
        if (error) *error = "Not a Parallels expandable image";
        return {};
    }
    const std::uint32_t version = le32(h.data() + 16), tracks = le32(h.data() + 28),
                        entries = le32(h.data() + 32), dataOff = le32(h.data() + 48),
                        flags = le32(h.data() + 52), inUse = le32(h.data() + 44);
    const std::uint64_t sectors = le64(h.data() + 36);
    const std::uint64_t fileBytes = std::uint64_t(file->capacity());
    if (version != 2 || tracks == 0 || entries == 0 || sectors == 0 ||
        sectors > std::uint64_t(std::numeric_limits<std::int64_t>::max()) / 512ULL ||
        (classic && (sectors >> 32) != 0) || (flags & ~1U) != 0 ||
        (inUse != 0 && inUse != 0x746f6e59U && inUse != 0x312e3276U)) {
        if (error) *error = "Unsupported or invalid Parallels header";
        return {};
    }
    const std::uint64_t batBytes = std::uint64_t(entries) * 4;
    if (batBytes > fileBytes - 64 ||
        batBytes > std::uint64_t(std::numeric_limits<std::size_t>::max())) {
        if (error) *error = "Parallels BAT is truncated";
        return {};
    }
    const std::uint64_t expectedEntries = sectors / tracks + (sectors % tracks != 0);
    const std::uint64_t minDataSector = (64 + batBytes + 511) / 512;
    if (expectedEntries != entries || (!classic && dataOff == 0) ||
        (dataOff != 0 && dataOff < minDataSector) ||
        (!classic && dataOff % tracks != 0)) {
        if (error) *error = "Invalid Parallels data offset or BAT size";
        return {};
    }
    const std::uint64_t dataStart = std::uint64_t(dataOff ? dataOff : minDataSector) * 512ULL;
    if (dataStart > fileBytes) {
        if (error) *error = "Parallels data offset is outside the image";
        return {};
    }
    const std::uint64_t extOff = le64(h.data() + 56);
    if (extOff != 0) {
        if (extOff > std::uint64_t(std::numeric_limits<std::int64_t>::max()) / 512ULL) {
            if (error) *error = "Invalid Parallels extension offset";
            return {};
        }
        const std::uint64_t extStart = extOff * 512ULL;
        if (extStart < dataStart || (extStart - dataStart) % (std::uint64_t(tracks) * 512ULL) != 0 ||
            extStart > fileBytes || std::uint64_t(tracks) * 512ULL > fileBytes - extStart) {
            if (error) *error = "Parallels extension is outside the image";
            return {};
        }
    }
    auto raw = file->readRange(64, batBytes);
    if (raw.size() != batBytes) {
        if (error) *error = "Parallels BAT is truncated";
        return {};
    }
    std::vector<std::uint32_t> bat(entries);
    std::vector<std::uint32_t> allocated;
    allocated.reserve(entries);
    const std::uint64_t clusterBytes = std::uint64_t(tracks) * 512ULL;
    for (std::uint32_t i = 0; i < entries; ++i) {
        bat[i] = le32(raw.data() + std::size_t(i) * 4);
        if (bat[i] == 0) continue;
        const std::uint64_t unit = ext ? clusterBytes : 512ULL;
        if (std::uint64_t(bat[i]) > std::numeric_limits<std::uint64_t>::max() / unit) {
            if (error) *error = "Parallels BAT entry overflows the image offset";
            return {};
        }
        const std::uint64_t start = std::uint64_t(bat[i]) * unit;
        if (start < dataStart || (start - dataStart) % clusterBytes != 0 || start > fileBytes ||
            clusterBytes > fileBytes - start) {
            if (error) *error = "Parallels BAT entry is outside the image";
            return {};
        }
        allocated.push_back(bat[i]);
    }
    std::sort(allocated.begin(), allocated.end());
    if (std::adjacent_find(allocated.begin(), allocated.end()) != allocated.end()) {
        if (error) *error = "Duplicate Parallels BAT entry";
        return {};
    }
    return std::make_shared<ParallelsStore>(file, sectors, tracks, std::move(bat), ext,
                                             (flags & 1U) != 0);
}
} // namespace fs
} // namespace peare

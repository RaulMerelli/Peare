#include "Jfs2Module.h"

#include "Compat.h"
#include "FsLevel.h"

#include "../fs/Jfs2Reader.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <utility>

namespace peare {
namespace {

const std::uint64_t kSectorBytes = 512;
const std::uint64_t kMaxVgdaSectors = 65536;

std::uint16_t be16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((static_cast<std::uint16_t>(p[0]) << 8) | p[1]);
}

std::uint32_t be32(const std::uint8_t* p) {
    return (static_cast<std::uint32_t>(p[0]) << 24) |
           (static_cast<std::uint32_t>(p[1]) << 16) |
           (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
}

bool readAt(const fs::ByteStorePtr& store, std::uint64_t offset, std::uint8_t* dst, std::size_t count) {
    if (!store || offset > static_cast<std::uint64_t>(INT64_MAX) ||
        store->capacity() < 0 ||
        count > static_cast<std::size_t>(INT_MAX) ||
        offset > static_cast<std::uint64_t>(store->capacity()) ||
        count > static_cast<std::uint64_t>(store->capacity()) - offset)
        return false;
    return store->readExactlyChecked(static_cast<std::int64_t>(offset), dst, static_cast<int>(count));
}

struct PhysicalVolume {
    std::array<std::uint8_t, 16> pvid{};
    std::array<std::uint8_t, 16> vgid{};
    std::uint16_t pvNumber = 0;
    std::uint32_t vgdaLength = 0;
    std::uint32_t vgdaSector[2] = {0, 0};
};

bool parsePhysicalVolume(const fs::ByteStorePtr& store, PhysicalVolume* pv) {
    if (!store || !pv || store->capacity() < 128 * static_cast<std::int64_t>(kSectorBytes)) return false;
    std::array<std::uint8_t, 512> boot{};
    if (!readAt(store, 0, boot.data(), boot.size())) return false;
    for (std::uint64_t sector : {7ULL, 70ULL}) {
        std::array<std::uint8_t, 512> record{};
        if (!readAt(store, sector * kSectorBytes, record.data(), record.size()) ||
            std::memcmp(record.data(), "_LVM", 4) != 0)
            continue;
        std::copy(boot.begin() + 128, boot.begin() + 144, pv->pvid.begin());
        std::copy(record.begin() + 4, record.begin() + 20, pv->vgid.begin());
        pv->vgdaLength = be32(record.data() + 24);
        pv->vgdaSector[0] = be32(record.data() + 28);
        pv->vgdaSector[1] = be32(record.data() + 32);
        pv->pvNumber = be16(record.data() + 44);
        return pv->pvNumber != 0 && pv->vgdaLength >= 51 && pv->vgdaLength <= kMaxVgdaSectors;
    }
    return false;
}

struct PpRef { std::size_t pv; std::uint64_t offset; std::uint8_t copy; };
struct LogicalVolume {
    std::string name;
    std::uint32_t declaredLps = 0;
    std::uint16_t stripeWidth = 0;
    std::vector<std::vector<PpRef> > lps;
};
struct VolumeGroup {
    std::vector<std::array<std::uint8_t, 16> > pvids;
    std::vector<LogicalVolume> lvs;
    std::uint64_t ppBytes = 0;
};

bool plausiblePvHeader(const std::uint8_t* p) {
    return be16(p + 16) > 0 && be16(p + 16) <= 32512 && be32(p + 20) != 0 &&
           be16(p + 26) > 0 && be16(p + 26) <= 1024;
}

bool parseVgda(const std::vector<std::uint8_t>& data,
               const std::array<std::uint8_t, 16>& expectedVgid, VolumeGroup* vg) {
    if (!vg || data.size() < 51 * 512 || data.size() % 512 != 0 ||
        !std::equal(expectedVgid.begin(), expectedVgid.end(), data.begin() + 8) ||
        !std::equal(data.begin(), data.begin() + 8, data.end() - 512)) return false;
    const std::size_t sectors = data.size() / 512;
    const std::uint16_t numLvs = be16(data.data() + 24);
    const std::uint16_t ppShift = be16(data.data() + 28);
    const std::uint16_t numPvs = be16(data.data() + 30);
    if (ppShift < 20 || ppShift > 40 || numLvs == 0 || numPvs == 0 || numLvs > 512 || numPvs > 32512)
        return false;
    std::size_t lvSectors = 0;
    for (std::size_t n : {16U, 32U}) {
        const std::size_t pvh = 1 + n;
        if (pvh * 512 + 32 <= data.size() && pvh + 3 * n + 1 < sectors &&
            plausiblePvHeader(data.data() + pvh * 512)) { lvSectors = n; break; }
    }
    if (!lvSectors) return false;
    if (sectors <= 1 + 2 * lvSectors) return false;
    const std::size_t namesAt = (sectors - 1 - 2 * lvSectors) * 512;
    std::vector<LogicalVolume> lvs(lvSectors * 16);
    for (std::size_t i = 0; i < lvs.size(); ++i) {
        const std::uint8_t* d = data.data() + 512 + i * 32;
        const std::uint32_t count = be32(d + 12);
        if (!count) continue;
        lvs[i].declaredLps = count;
        lvs[i].stripeWidth = be16(d + 22);
        const std::uint8_t* name = data.data() + namesAt + i * 64;
        std::size_t len = 0;
        while (len < 64 && name[len]) ++len;
        lvs[i].name.assign(reinterpret_cast<const char*>(name), len);
    }
    std::vector<std::array<std::uint8_t, 16> > pvids;
    std::map<std::pair<std::size_t, std::uint32_t>, std::vector<PpRef> > maps;
    std::size_t sector = 1 + lvSectors;
    while (pvids.size() < numPvs && sector * 512 + 32 <= namesAt) {
        const std::uint8_t* h = data.data() + sector * 512;
        if (!plausiblePvHeader(h)) { ++sector; continue; }
        std::array<std::uint8_t, 16> pvid{};
        std::copy(h, h + 16, pvid.begin());
        if (std::find(pvids.begin(), pvids.end(), pvid) != pvids.end()) { ++sector; continue; }
        const std::uint16_t ppCount = be16(h + 16);
        const std::uint64_t first = static_cast<std::uint64_t>(be32(h + 20)) * kSectorBytes;
        const std::uint64_t mapBytes = 32ULL * (1 + ppCount);
        if (mapBytes > namesAt - sector * 512) return false;
        for (std::uint16_t i = 0; i < ppCount; ++i) {
            const std::uint8_t* e = h + 32 + static_cast<std::size_t>(i) * 32;
            const std::uint16_t lv = be16(e);
            const std::uint32_t lp = be32(e + 4);
            if (!lv || !lp || lv > lvs.size() || lp > (1U << 24)) continue;
            maps[std::make_pair(static_cast<std::size_t>(lv - 1), lp - 1)].push_back(
                PpRef{pvids.size(), first + (static_cast<std::uint64_t>(i) << ppShift), e[8]});
        }
        pvids.push_back(pvid);
        sector += static_cast<std::size_t>((mapBytes + 511) / 512);
    }
    if (pvids.size() != numPvs) return false;
    for (const auto& map : maps) {
        LogicalVolume& lv = lvs[map.first.first];
        const std::size_t lp = map.first.second;
        if (lv.lps.size() <= lp) lv.lps.resize(lp + 1);
        lv.lps[lp] = map.second;
        std::sort(lv.lps[lp].begin(), lv.lps[lp].end(), [](const PpRef& a, const PpRef& b) {
            return a.copy < b.copy;
        });
    }
    vg->pvids.swap(pvids);
    vg->ppBytes = 1ULL << ppShift;
    vg->lvs.clear();
    for (LogicalVolume& lv : lvs)
        if (lv.declaredLps && !lv.name.empty()) vg->lvs.push_back(std::move(lv));
    return true;
}

class AixLvStore final : public fs::IByteStore {
public:
    AixLvStore(std::vector<fs::ByteStorePtr> pvs, std::vector<std::vector<PpRef> > lps,
               std::uint64_t ppBytes)
        : pvs_(std::move(pvs)), lps_(std::move(lps)), ppBytes_(ppBytes) {}
    std::int64_t capacity() const override {
        if (ppBytes_ && lps_.size() > static_cast<std::size_t>(INT64_MAX / ppBytes_)) return -1;
        return static_cast<std::int64_t>(lps_.size() * ppBytes_);
    }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        const std::int64_t size = capacity();
        if (!dst || pos < 0 || count <= 0 || size < 0 || pos >= size) return 0;
        const int wanted = static_cast<int>(std::min<std::int64_t>(count, size - pos));
        int done = 0;
        while (done < wanted) {
            const std::uint64_t at = static_cast<std::uint64_t>(pos + done);
            const std::size_t lp = static_cast<std::size_t>(at / ppBytes_);
            const std::uint64_t inPp = at % ppBytes_;
            const int chunk = static_cast<int>(std::min<std::uint64_t>(wanted - done, ppBytes_ - inPp));
            bool read = false;
            if (lp < lps_.size()) for (const PpRef& ref : lps_[lp]) {
                if (ref.pv >= pvs_.size() || !pvs_[ref.pv] ||
                    ref.offset > static_cast<std::uint64_t>(pvs_[ref.pv]->capacity()) ||
                    inPp > static_cast<std::uint64_t>(pvs_[ref.pv]->capacity()) - ref.offset ||
                    chunk > static_cast<std::uint64_t>(pvs_[ref.pv]->capacity()) - ref.offset - inPp)
                    continue;
                if (pvs_[ref.pv]->read(static_cast<std::int64_t>(ref.offset + inPp), dst + done, chunk) == chunk) {
                    read = true; break;
                }
            }
            if (!read) return done;
            done += chunk;
        }
        return done;
    }
private:
    std::vector<fs::ByteStorePtr> pvs_;
    std::vector<std::vector<PpRef> > lps_;
    std::uint64_t ppBytes_;
};

}  // namespace

ModulePtr Jfs2Module::open(const fs::ByteStorePtr& volume, const QString& sourceName,
                           const QString& subPath) {
    auto module = peare::makeUnique<Jfs2Module>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::JFS2;
    fs::Jfs2Reader reader(volume);
    if (!reader.valid()) {
        module->info_.error = QString::fromStdString(reader.error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QStringLiteral("AIX JFS2 (read-only)");
    buildFsLevel(reader, volume, subPath.toStdString(), ModuleFormat::JFS2,
                 QStringLiteral("JFS2_FILE"), QStringLiteral("JFS2_DIR"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr Jfs2Module::openParts(const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts) {
    if (parts.size() < 2) return ModulePtr();
    std::vector<PhysicalVolume> records(parts.size());
    for (std::size_t i = 0; i < parts.size(); ++i)
        if (!parsePhysicalVolume(parts[i].first, &records[i])) return ModulePtr();
    VolumeGroup group;
    bool foundVgda = false;
    for (const PhysicalVolume& pv : records) {
        for (std::uint32_t psn : pv.vgdaSector) {
            if (!psn || pv.vgdaLength > static_cast<std::uint64_t>(INT_MAX) / 512) continue;
            std::vector<std::uint8_t> bytes(static_cast<std::size_t>(pv.vgdaLength) * 512);
            const auto part = std::find_if(parts.begin(), parts.end(), [&](const std::pair<fs::ByteStorePtr, QString>& item) {
                PhysicalVolume candidate;
                return parsePhysicalVolume(item.first, &candidate) && candidate.pvid == pv.pvid;
            });
            if (part == parts.end() || !readAt(part->first, static_cast<std::uint64_t>(psn) * 512,
                                               bytes.data(), bytes.size())) continue;
            if (parseVgda(bytes, pv.vgid, &group)) { foundVgda = true; break; }
        }
        if (foundVgda) break;
    }
    if (!foundVgda) return ModulePtr();

    std::vector<fs::ByteStorePtr> pvs(group.pvids.size());
    for (std::size_t n = 0; n < group.pvids.size(); ++n) {
        for (std::size_t p = 0; p < parts.size(); ++p) {
            if (records[p].pvid == group.pvids[n]) { pvs[n] = parts[p].first; break; }
        }
    }
    for (LogicalVolume& lv : group.lvs) {
        if (lv.stripeWidth > 1 || lv.lps.size() != lv.declaredLps || lv.lps.empty()) continue;
        bool complete = true;
        for (const std::vector<PpRef>& copies : lv.lps)
            if (copies.size() != 1 || copies[0].pv >= pvs.size() || !pvs[copies[0].pv]) complete = false;
        if (!complete) continue;
        fs::ByteStorePtr volume = std::make_shared<AixLvStore>(pvs, lv.lps, group.ppBytes);
        fs::Jfs2Reader reader(volume);
        if (reader.valid()) return open(volume, parts[0].second + QStringLiteral(" [") +
                                       QString::fromStdString(lv.name) + QStringLiteral("]"));
    }
    return ModulePtr();
}

}  // namespace peare

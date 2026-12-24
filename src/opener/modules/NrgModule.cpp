#include "NrgModule.h"

#include "Compat.h"
#include "../fs/NrgReader.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace peare {
namespace {

QString trackModeName(std::uint32_t mode) {
    switch (mode) {
    case 0: return QStringLiteral("Mode 1 / 2048");
    case 2: return QStringLiteral("Mode 2 Form 1 / 2048");
    case 3: return QStringLiteral("Mode 2 / 2336");
    case 6: return QStringLiteral("Mode 2 mixed / 2336");
    case 7: return QStringLiteral("Audio / 2352");
    case 0x20: return QStringLiteral("Mode 2 / 2336");
    default: return QStringLiteral("Unknown");
    }
}

class NrgPayloadStore final : public fs::IByteStore {
public:
    NrgPayloadStore(fs::ByteStorePtr raw, std::int64_t sectorSize, std::int64_t offset)
        : raw_(std::move(raw)), sectorSize_(sectorSize), offset_(offset) {}

    std::int64_t capacity() const override {
        if (!raw_ || sectorSize_ <= 0) return 0;
        return (raw_->capacity() / sectorSize_) * 2048;
    }

    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        const std::int64_t total = capacity();
        if (!raw_ || pos < 0 || count <= 0 || pos >= total) return 0;
        const int wanted = static_cast<int>(std::min<std::int64_t>(count, total - pos));
        int produced = 0;
        while (produced < wanted) {
            const std::int64_t logical = pos + produced;
            const std::int64_t sector = logical / 2048;
            const std::int64_t within = logical % 2048;
            const int chunk = static_cast<int>(std::min<std::int64_t>(2048 - within,
                                                                      wanted - produced));
            const int got = raw_->read(sector * sectorSize_ + offset_ + within,
                                       dst + produced, chunk);
            if (got <= 0) break;
            produced += got;
        }
        return produced;
    }

private:
    fs::ByteStorePtr raw_;
    std::int64_t sectorSize_ = 0;
    std::int64_t offset_ = 0;
};

bool hasFilesystemAt(const fs::ByteStorePtr& raw, std::int64_t sectorSize,
                     std::int64_t payloadOffset) {
    if (!raw || sectorSize <= 0) return false;
    std::uint8_t marker[5];
    const std::int64_t firstDescriptor = 16 * sectorSize + payloadOffset;
    if (firstDescriptor + 6 <= raw->capacity() &&
        raw->read(firstDescriptor + 1, marker, sizeof(marker)) == sizeof(marker) &&
        std::memcmp(marker, "CD001", sizeof(marker)) == 0)
        return true;
    for (int i = 0; i < 64; ++i) {
        const std::int64_t offset = (16 + i) * sectorSize + payloadOffset + 1;
        if (offset + 5 > raw->capacity() || raw->read(offset, marker, sizeof(marker)) != sizeof(marker))
            break;
        if (std::memcmp(marker, "NSR02", sizeof(marker)) == 0 ||
            std::memcmp(marker, "NSR03", sizeof(marker)) == 0)
            return true;
        if (std::memcmp(marker, "BEA01", sizeof(marker)) != 0 &&
            std::memcmp(marker, "BOOT2", sizeof(marker)) != 0 &&
            std::memcmp(marker, "CD001", sizeof(marker)) != 0 &&
            std::memcmp(marker, "CDW02", sizeof(marker)) != 0 &&
            std::memcmp(marker, "TEA01", sizeof(marker)) != 0)
            break;
    }
    return false;
}

}  // namespace

ModulePtr NrgModule::open(const fs::ByteStorePtr& file, const QString& sourceName) {
    auto module = peare::makeUnique<NrgModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::NRG;
    module->info_.description = QStringLiteral("Nero optical disc image");
    fs::NrgImage image;
    std::string error;
    if (!fs::openNrg(file, &image, &error)) {
        module->info_.error = QString::fromStdString(error);
        return ModulePtr(std::move(module));
    }

    QString summary = QStringLiteral(
        "Footer: %1\nSessions: %2\nTrack tables: %3\nTracks: %4\nCue points: %5\nMedia type: %6\n")
        .arg(image.nero5 ? QStringLiteral("NER5 (64-bit offsets)")
                         : QStringLiteral("NERO (32-bit offsets)"))
        .arg(image.sessions ? image.sessions : 1)
        .arg(image.trackTables)
        .arg(image.tracks.size())
        .arg(image.cuePoints.size())
        .arg(image.mediaType);
    ResourceEntry metadata;
    metadata.type = QStringLiteral("NRG_METADATA");
    metadata.name = QStringLiteral("disc-info.txt");
    metadata.language = QStringLiteral("neutral");
    metadata.data = summary.toUtf8();
    metadata.dataSize = quint64(metadata.data.size());
    metadata.format = ModuleFormat::NRG;
    metadata.hierarchyPath = QStringList() << QStringLiteral("Disc information") << metadata.name;
    module->resources_.push_back(std::move(metadata));

    for (const fs::NrgTrack& track : image.tracks) {
        const QString trackGroup = image.trackTables > 1
            ? QStringLiteral("Track table %1").arg(track.table)
            : QStringLiteral("Tracks");
        const QString name = QStringLiteral("Track %1 - %2")
            .arg(track.number, 2, 10, QLatin1Char('0')).arg(trackModeName(track.mode));
        ResourceEntry entry;
        entry.type = track.mode == 7 ? QStringLiteral("NRG_AUDIO_TRACK")
                                     : QStringLiteral("NRG_DATA_TRACK");
        entry.name = name;
        entry.language = QStringLiteral("neutral");
        entry.dataSize = quint64(track.length);
        entry.format = ModuleFormat::NRG;
        fs::ByteStorePtr raw = std::make_shared<fs::SubStore>(file,
            static_cast<std::int64_t>(track.offset), static_cast<std::int64_t>(track.length));
        entry.dataOffset = quint64(track.offset);
        entry.content = raw;
        entry.isEmbeddedFile = track.mode != 7;
        if ((track.mode == 3 || track.mode == 6 || track.mode == 0x20) &&
            track.sectorSize == 2336) {
            std::int64_t payloadOffset = 8;
            if (!hasFilesystemAt(raw, track.sectorSize, payloadOffset) &&
                hasFilesystemAt(raw, track.sectorSize, 0))
                payloadOffset = 0;
            if (hasFilesystemAt(raw, track.sectorSize, payloadOffset)) {
                entry.content = std::make_shared<NrgPayloadStore>(raw, track.sectorSize,
                                                                  payloadOffset);
                entry.dataSize = quint64(entry.content->capacity());
            } else {
                entry.isEmbeddedFile = false;
            }
        }
        entry.hierarchyPath = QStringList() << trackGroup << name;
        module->resources_.push_back(std::move(entry));

        ResourceEntry trackInfo;
        trackInfo.type = QStringLiteral("NRG_TRACK_METADATA");
        trackInfo.name = image.trackTables > 1
            ? QStringLiteral("Table %1 Track %2.txt").arg(track.table)
                  .arg(track.number, 2, 10, QLatin1Char('0'))
            : QStringLiteral("Track %1.txt").arg(track.number, 2, 10, QLatin1Char('0'));
        trackInfo.language = QStringLiteral("neutral");
        const QString text = QStringLiteral(
            "Track number: %1\nTrack table: %2\nMode: %3\nSector size: %4\n"
            "File offset: %5\nByte length: %6\nStart LSN: %7\n")
            .arg(track.number).arg(track.table).arg(track.mode).arg(track.sectorSize)
            .arg(track.offset).arg(track.length).arg(track.startLsn);
        trackInfo.data = text.toUtf8();
        trackInfo.dataSize = quint64(trackInfo.data.size());
        trackInfo.format = ModuleFormat::NRG;
        trackInfo.hierarchyPath = QStringList() << QStringLiteral("Track information") << trackInfo.name;
        module->resources_.push_back(std::move(trackInfo));
    }
    for (std::size_t i = 0; i < image.cuePoints.size(); ++i) {
        const fs::NrgCuePoint& cue = image.cuePoints[i];
        const QString name = QStringLiteral("Cue %1").arg(i + 1, 4, 10, QLatin1Char('0'));
        const QString text = QStringLiteral(
            "Type: 0x%1\nTrack byte: 0x%2\nAddress/control: 0x%3\nReserved: 0x%4\nLSN: %5\n")
            .arg(cue.type, 2, 16, QLatin1Char('0'))
            .arg(cue.track, 2, 16, QLatin1Char('0'))
            .arg(cue.addressControl, 2, 16, QLatin1Char('0'))
            .arg(cue.reserved, 2, 16, QLatin1Char('0'))
            .arg(cue.lsn);
        ResourceEntry entry;
        entry.type = QStringLiteral("NRG_CUE_POINT");
        entry.name = name;
        entry.language = QStringLiteral("neutral");
        entry.data = text.toUtf8();
        entry.dataSize = quint64(entry.data.size());
        entry.format = ModuleFormat::NRG;
        entry.hierarchyPath = QStringList() << QStringLiteral("Cue points") << name;
        module->resources_.push_back(std::move(entry));
    }
    return ModulePtr(std::move(module));
}

}  // namespace peare

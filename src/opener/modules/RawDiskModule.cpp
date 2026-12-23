#include "RawDiskModule.h"
#include "Compat.h"

#include "../fs/PartitionTable.h"
#include "../fs/NhdDisk.h"

#include <QFile>

#include <utility>

namespace peare {
namespace {

fs::ByteStorePtr storeForFile(const QString& path) {
    auto holder = std::make_shared<QFile>(path);
    if (!holder->open(QIODevice::ReadOnly)) return nullptr;
    const qint64 size = holder->size();
    uchar* mapped = size > 0 ? holder->map(0, size) : nullptr;
    if (mapped)
        return std::make_shared<fs::ExternalStore>(
            reinterpret_cast<const std::uint8_t*>(mapped), std::int64_t(size),
            std::static_pointer_cast<void>(holder));
    const QByteArray bytes = holder->readAll();
    return std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(bytes.constData()), std::size_t(bytes.size()));
}

}  // namespace

ModulePtr RawDiskModule::open(const fs::ByteStorePtr& disk, const QString& sourceName,
                              ModuleFormat format, const fs::NhdGeometry* nhdGeometry) {
    auto module = peare::makeUnique<RawDiskModule>();
    module->info_.filePath = sourceName;
    module->info_.format = format;
    module->info_.description = format == ModuleFormat::ANDROID_SPARSE
        ? QStringLiteral("Android sparse disk image") : QStringLiteral("Raw disk image");
    if (format == ModuleFormat::SPARSEIMAGE)
        module->info_.description = QStringLiteral("Apple sparseimage disk image");
    if (format == ModuleFormat::HDX)
        module->info_.description = QStringLiteral("86Box HDX disk image");
    if (format == ModuleFormat::NHD)
        module->info_.description = QStringLiteral("T98-Next NHD disk image");
    if (!disk) {
        module->info_.error = QStringLiteral("Cannot open raw disk image");
        return ModulePtr(std::move(module));
    }
    module->disk_ = disk;

    bool pc98Table = false;
    std::string pc98Error;
    std::vector<fs::PartitionInfo> parts;
    if (nhdGeometry) parts = fs::readNhdPc98Partitions(disk, *nhdGeometry, &pc98Table, &pc98Error);
    if (!pc98Error.empty()) {
        module->info_.error = QString::fromStdString(pc98Error);
        return ModulePtr(std::move(module));
    }
    if (!pc98Table)
        parts = fs::readPartitionTable(disk, nhdGeometry ? nhdGeometry->sectorSize : 512);
    if (parts.empty()) {
        ResourceEntry entry;
        entry.type = QStringLiteral("DISK_PARTITION");
        entry.isEmbeddedFile = true;
        entry.name = QStringLiteral("Whole disk");
        entry.language = QStringLiteral("neutral");
        entry.dataOffset = 0;
        entry.dataSize = quint64(disk->capacity());
        entry.format = ModuleFormat::RAW_DISK;
        entry.content = disk;
        module->resources_.push_back(std::move(entry));
        return ModulePtr(std::move(module));
    }

    const std::vector<fs::ByteStorePtr> contextStores = pc98Table
        ? std::vector<fs::ByteStorePtr>(parts.size())
        : fs::makePartitionContextStores(disk, parts, nhdGeometry ? nhdGeometry->sectorSize : 512);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const fs::PartitionInfo& p = parts[i];
        ResourceEntry entry;
        entry.type = QStringLiteral("DISK_PARTITION");
        entry.isEmbeddedFile = true;
        entry.name = p.typeName.empty()
            ? QStringLiteral("Partition %1").arg(i + 1)
            : QStringLiteral("Partition %1 — %2").arg(i + 1)
                  .arg(QString::fromStdString(p.typeName));
        entry.language = QStringLiteral("neutral");
        entry.dataOffset = quint64(p.offset);
        entry.dataSize = quint64(p.length);
        entry.format = ModuleFormat::RAW_DISK;
        entry.content = p.content ? p.content : contextStores[i];
        if (!entry.content)
            entry.content = std::make_shared<fs::SubStore>(disk, p.offset, p.length);
        module->resources_.push_back(std::move(entry));
    }
    return ModulePtr(std::move(module));
}

ModulePtr RawDiskModule::open(const QString& filePath) {
    return open(storeForFile(filePath), filePath);
}

}  // namespace peare

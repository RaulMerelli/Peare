#include "SparseBundleModule.h"
#include "Compat.h"
#include "../fs/PartitionTable.h"
#include "../fs/SparseBundleDisk.h"

namespace peare {

ModulePtr SparseBundleModule::open(const QString& path) {
    auto module = peare::makeUnique<SparseBundleModule>();
    module->info_.filePath = path;
    module->info_.format = ModuleFormat::SPARSEBUNDLE;
    module->info_.description = QStringLiteral("Apple sparsebundle disk image");
    QStringList sources;
    std::string error;
    const auto disk = fs::openSparseBundle(path, &sources, &error);
    if (!disk) {
        module->info_.error = QString::fromStdString(error);
        return ModulePtr(std::move(module));
    }
    module->addSourceFiles(sources);
    const auto parts = fs::readPartitionTable(disk);
    const auto contexts = fs::makePartitionContextStores(disk, parts);
    const auto add = [&](const QString& name, std::int64_t offset, std::int64_t length,
                         const fs::ByteStorePtr& content) {
        ResourceEntry entry;
        entry.type = QStringLiteral("DISK_PARTITION");
        entry.name = name;
        entry.language = QStringLiteral("neutral");
        entry.isEmbeddedFile = true;
        entry.format = ModuleFormat::RAW_DISK;
        entry.dataOffset = quint64(offset);
        entry.dataSize = quint64(length);
        entry.content = content ? content : std::make_shared<fs::SubStore>(disk, offset, length);
        module->resources_.push_back(std::move(entry));
    };
    if (parts.empty()) add(QStringLiteral("Whole disk"), 0, disk->capacity(), nullptr);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto& p = parts[i];
        const QString label = p.typeName.empty() ? QStringLiteral("Partition %1").arg(i + 1)
            : QStringLiteral("Partition %1 \u2014 %2").arg(i + 1).arg(QString::fromStdString(p.typeName));
        add(label, p.offset, p.length, p.content ? p.content : contexts[i]);
    }
    return ModulePtr(std::move(module));
}

}  // namespace peare

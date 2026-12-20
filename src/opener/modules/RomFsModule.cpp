#include "RomFsModule.h"

#include "Compat.h"
#include "FsLevel.h"
#include "../fs/QFileByteStore.h"
#include "../fs/RomFsReader.h"

namespace peare {

bool RomFsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::RomFsReader::hasHeader(image);
}

bool RomFsModule::hasPrefix(const QByteArray& data) {
    return fs::RomFsReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                      static_cast<std::size_t>(data.size()));
}

ModulePtr RomFsModule::open(const fs::ByteStorePtr& image, const QString& name,
                            const QString& subPath) {
    auto module = peare::makeUnique<RomFsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::ROMFS;
    auto reader = std::make_shared<fs::RomFsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::ROMFS,
                 QStringLiteral("ROMFS_FILE"), QStringLiteral("ROMFS_DIR"),
                 module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr RomFsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

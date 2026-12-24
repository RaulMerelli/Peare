#include "BeFsModule.h"

#include "Compat.h"
#include "FsLevel.h"
#include "../fs/BeFsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool BeFsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::BeFsReader::hasHeader(image);
}

bool BeFsModule::hasPrefix(const QByteArray& data) {
    return fs::BeFsReader::hasPrefix(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
}

ModulePtr BeFsModule::open(const fs::ByteStorePtr& image, const QString& name,
                           const QString& subPath) {
    auto module = peare::makeUnique<BeFsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::BEFS;
    auto reader = std::make_shared<fs::BeFsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::BEFS,
                 QStringLiteral("BEFS_FILE"), QStringLiteral("BEFS_DIR"),
                 module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr BeFsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

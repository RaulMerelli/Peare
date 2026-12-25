#include "ReFsModule.h"

#include "Compat.h"
#include "FsLevel.h"
#include "../fs/QFileByteStore.h"
#include "../fs/ReFsReader.h"


namespace peare {

bool ReFsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::ReFsReader::hasHeader(image);
}

bool ReFsModule::hasPrefix(const QByteArray& data) {
    return fs::ReFsReader::hasPrefix(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
}

ModulePtr ReFsModule::open(const fs::ByteStorePtr& image, const QString& name,
                           const QString& subPath) {
    auto module = peare::makeUnique<ReFsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::REFS;
    auto reader = std::make_shared<fs::ReFsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::REFS,
                 QStringLiteral("REFS_FILE"), QStringLiteral("REFS_DIR"),
                 module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr ReFsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

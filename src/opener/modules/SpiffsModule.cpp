#include "SpiffsModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/SpiffsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool SpiffsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::SpiffsReader::detect(image);
}

ModulePtr SpiffsModule::open(const fs::ByteStorePtr& image, const QString& name,
                             const QString& subPath) {
    auto module = peare::makeUnique<SpiffsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::SPIFFS;
    module->info_.description = QStringLiteral("SPIFFS volume");
    auto reader = std::make_shared<fs::SpiffsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::SPIFFS,
                 QStringLiteral("SPIFFS_FILE"), QStringLiteral("SPIFFS_DIR"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr SpiffsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

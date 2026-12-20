#include "ProDosModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/ProDosReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool ProDosModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::ProDosReader::hasHeader(image);
}

bool ProDosModule::hasPrefix(const QByteArray& data) {
    return fs::ProDosReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                      std::size_t(data.size()));
}

ModulePtr ProDosModule::open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath) {
    auto module = peare::makeUnique<ProDosModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::PRODOS;
    auto reader = std::make_shared<fs::ProDosReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::PRODOS,
                 QStringLiteral("PRODOS_FILE"), QStringLiteral("PRODOS_DIRECTORY"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr ProDosModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

#include "PascalModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/PascalReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool PascalModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::PascalReader::hasHeader(image);
}

bool PascalModule::hasPrefix(const QByteArray& data) {
    return fs::PascalReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                       std::size_t(data.size()));
}

ModulePtr PascalModule::open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath) {
    auto module = peare::makeUnique<PascalModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::PASCAL;
    auto reader = std::make_shared<fs::PascalReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::PASCAL,
                 QStringLiteral("PASCAL_FILE"), QStringLiteral("PASCAL_DIRECTORY"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr PascalModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

#include "AdfsModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/AdfsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool AdfsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::AdfsReader::hasHeader(image);
}

bool AdfsModule::hasPrefix(const QByteArray& data) {
    return fs::AdfsReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                     static_cast<std::size_t>(data.size()));
}

ModulePtr AdfsModule::open(const fs::ByteStorePtr& image, const QString& name,
                           const QString& subPath) {
    auto module = peare::makeUnique<AdfsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::ADFS;
    auto reader = std::make_shared<fs::AdfsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::ADFS,
                 QStringLiteral("ADFS_FILE"), QStringLiteral("ADFS_DIRECTORY"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr AdfsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

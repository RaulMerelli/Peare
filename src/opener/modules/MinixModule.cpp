#include "MinixModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/MinixReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool MinixModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::MinixReader::hasHeader(image);
}

bool MinixModule::hasPrefix(const QByteArray& data) {
    return fs::MinixReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                    std::size_t(data.size()));
}

ModulePtr MinixModule::open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath) {
    auto module = peare::makeUnique<MinixModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::MINIX;
    auto reader = std::make_shared<fs::MinixReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::MINIX,
                 QStringLiteral("MINIX_FILE"), QStringLiteral("MINIX_DIR"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr MinixModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

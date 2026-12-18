#include "JffsModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/JffsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool JffsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::JffsReader::hasHeader(image);
}

bool JffsModule::hasPrefix(const QByteArray& data) {
    return fs::JffsReader::hasPrefix(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
}

ModulePtr JffsModule::open(const fs::ByteStorePtr& image, const QString& name,
                           const QString& subPath) {
    auto module = peare::makeUnique<JffsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::JFFS;
    module->info_.description = QStringLiteral("JFFS volume");
    auto reader = std::make_shared<fs::JffsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::JFFS,
                 QStringLiteral("JFFS_FILE"), QStringLiteral("JFFS_DIR"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr JffsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

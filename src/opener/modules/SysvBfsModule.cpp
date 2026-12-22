#include "SysvBfsModule.h"

#include "Compat.h"
#include "FsLevel.h"
#include "../fs/QFileByteStore.h"
#include "../fs/SysvBfsReader.h"

namespace peare {

bool SysvBfsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::SysvBfsReader::hasHeader(image);
}

bool SysvBfsModule::hasPrefix(const QByteArray& data) {
    return fs::SysvBfsReader::hasPrefix(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
}

ModulePtr SysvBfsModule::open(const fs::ByteStorePtr& image, const QString& name,
                              const QString& subPath) {
    auto module = peare::makeUnique<SysvBfsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::SYSV_BFS;
    auto reader = std::make_shared<fs::SysvBfsReader>(image);
    if (!reader->valid() || !reader->validateRoot()) {
        module->info_.error = reader->valid() ? QStringLiteral("Invalid System V BFS directory")
                                              : QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::SYSV_BFS,
                 QStringLiteral("SYSV_BFS_FILE"), QStringLiteral("SYSV_BFS_DIR"),
                 module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr SysvBfsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

#include "AcornDfsModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/AcornDfsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool AcornDfsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::AcornDfsReader::hasHeader(image);
}

bool AcornDfsModule::hasPrefix(const QByteArray& data) {
    return fs::AcornDfsReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                         std::size_t(data.size()));
}

ModulePtr AcornDfsModule::open(const fs::ByteStorePtr& image, const QString& name,
                               const QString& subPath) {
    auto module = peare::makeUnique<AcornDfsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::ACORN_DFS;
    auto reader = std::make_shared<fs::AcornDfsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::ACORN_DFS,
                 QStringLiteral("ACORN_DFS_FILE"), QStringLiteral("ACORN_DFS_DIRECTORY"),
                 module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr AcornDfsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

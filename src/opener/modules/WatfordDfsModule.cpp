#include "WatfordDfsModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/AcornDfsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool WatfordDfsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::AcornDfsReader::hasWatfordHeader(image);
}

bool WatfordDfsModule::hasPrefix(const QByteArray& data) {
    return fs::AcornDfsReader::hasWatfordPrefix(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
}

ModulePtr WatfordDfsModule::open(const fs::ByteStorePtr& image, const QString& name,
                                 const QString& subPath) {
    auto module = peare::makeUnique<WatfordDfsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::WATFORD_DFS;
    auto reader = std::make_shared<fs::AcornDfsReader>(image, true);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::WATFORD_DFS,
                 QStringLiteral("WATFORD_DFS_FILE"), QStringLiteral("WATFORD_DFS_DIRECTORY"),
                 module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr WatfordDfsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

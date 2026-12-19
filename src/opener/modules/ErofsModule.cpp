#include "ErofsModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/ErofsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool ErofsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::ErofsReader::hasHeader(image);
}

bool ErofsModule::hasPrefix(const QByteArray& data) {
    return fs::ErofsReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                    std::size_t(data.size()));
}

ModulePtr ErofsModule::open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath) {
    auto module = peare::makeUnique<ErofsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::Erofs;
    module->info_.description = QStringLiteral("EROFS volume");
    auto reader = std::make_shared<fs::ErofsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::Erofs,
                 QStringLiteral("EROFS_FILE"), QStringLiteral("EROFS_DIR"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr ErofsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

ModulePtr ErofsModule::openParts(const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts) {
    if (parts.empty() || !parts[0].first) return {};
    std::vector<fs::ByteStorePtr> devices;
    for (std::size_t i = 1; i < parts.size(); ++i) devices.push_back(parts[i].first);
    return open(std::make_shared<fs::ErofsVolumeStore>(parts[0].first, std::move(devices)), parts[0].second);
}

}  // namespace peare

#include "F2fsModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/F2fsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool F2fsModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::F2fsReader::hasHeader(image);
}

bool F2fsModule::hasPrefix(const QByteArray& data) {
    return fs::F2fsReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                    std::size_t(data.size()));
}

ModulePtr F2fsModule::openVolume(const fs::ByteStorePtr& image, const QString& name, const QString& subPath,
                                 const std::vector<fs::ByteStorePtr>& devices) {
    auto module = peare::makeUnique<F2fsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::F2FS;
    module->info_.description = QStringLiteral("F2FS volume");
    auto reader = std::make_shared<fs::F2fsReader>(image, devices);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::F2FS,
                 QStringLiteral("F2FS_FILE"), QStringLiteral("F2FS_DIR"), module->resources_,
                 [reader](const std::string& path) { return reader->openFile(path); });
    return ModulePtr(std::move(module));
}
ModulePtr F2fsModule::open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath) {
    return openVolume(image, name, subPath, {});
}

ModulePtr F2fsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

ModulePtr F2fsModule::openParts(const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts) {
    if (parts.empty() || !parts[0].first) return {};
    std::vector<fs::ByteStorePtr> devices;
    for (std::size_t i = 1; i < parts.size(); ++i) devices.push_back(parts[i].first);
    return openVolume(parts[0].first, parts[0].second, {}, devices);
}

}  // namespace peare

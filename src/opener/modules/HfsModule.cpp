#include "HfsModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/HfsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool HfsModule::hasHeader(const fs::ByteStorePtr& image) {
    std::uint8_t header[1024 + 162];
    return image && image->readExactlyChecked(0, header, sizeof(header)) &&
           fs::HfsReader::hasPrefix(header, sizeof(header));
}

bool HfsModule::hasPrefix(const QByteArray& data) {
    return fs::HfsReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                    std::size_t(data.size()));
}

ModulePtr HfsModule::open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath) {
    auto module = peare::makeUnique<HfsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::HFS;
    auto reader = std::make_shared<fs::HfsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::HFS,
                 QStringLiteral("HFS_FILE"), QStringLiteral("HFS_DIRECTORY"), module->resources_,
                 [reader](const std::string& path) { return reader->openFile(path); });
    return ModulePtr(std::move(module));
}

ModulePtr HfsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

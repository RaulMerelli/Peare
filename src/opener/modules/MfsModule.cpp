#include "MfsModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/MfsReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool MfsModule::hasHeader(const fs::ByteStorePtr& image) {
    std::uint8_t header[1024 + 64];
    return image && image->readExactlyChecked(0, header, sizeof(header)) &&
           fs::MfsReader::hasPrefix(header, sizeof(header));
}

bool MfsModule::hasPrefix(const QByteArray& data) {
    return fs::MfsReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                    std::size_t(data.size()));
}

ModulePtr MfsModule::open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath) {
    auto module = peare::makeUnique<MfsModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::MFS;
    auto reader = std::make_shared<fs::MfsReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::MFS,
                 QStringLiteral("MFS_FILE"), QStringLiteral("MFS_DIRECTORY"), module->resources_,
                 [reader](const std::string& path) { return reader->openFile(path); });
    return ModulePtr(std::move(module));
}

ModulePtr MfsModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

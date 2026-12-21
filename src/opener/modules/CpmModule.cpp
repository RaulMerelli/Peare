#include "CpmModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/CpmReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool CpmModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::CpmReader::hasHeader(image);
}

bool CpmModule::hasImage(const QByteArray& data) {
    return fs::CpmReader::hasImage(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                   std::size_t(data.size()));
}

bool CpmModule::hasPrefix(const QByteArray& data, qint64 imageSize) {
    return fs::CpmReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                    std::size_t(data.size()), imageSize);
}

ModulePtr CpmModule::open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath) {
    auto module = peare::makeUnique<CpmModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::CPM;
    auto reader = std::make_shared<fs::CpmReader>(image, name.toStdString());
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::CPM,
                 QStringLiteral("CPM_FILE"), QStringLiteral("CPM_USER"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr CpmModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

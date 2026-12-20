#include "AppleDosModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/AppleDosReader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool AppleDosModule::hasHeader(const fs::ByteStorePtr& image) {
    return fs::AppleDosReader::hasHeader(image);
}

bool AppleDosModule::hasPrefix(const QByteArray& data) {
    return fs::AppleDosReader::hasPrefix(reinterpret_cast<const std::uint8_t*>(data.constData()),
                                        std::size_t(data.size()));
}

ModulePtr AppleDosModule::open(const fs::ByteStorePtr& image, const QString& name,
                               const QString& subPath) {
    auto module = peare::makeUnique<AppleDosModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::APPLE_DOS;
    auto reader = std::make_shared<fs::AppleDosReader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::APPLE_DOS,
                 QStringLiteral("APPLE_DOS_FILE"), QStringLiteral("APPLE_DOS_DIRECTORY"),
                 module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr AppleDosModule::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

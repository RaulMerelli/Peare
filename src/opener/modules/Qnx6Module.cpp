#include "Qnx6Module.h"

#include "Compat.h"
#include "FsLevel.h"
#include "../fs/QFileByteStore.h"
#include "../fs/Qnx6Reader.h"

namespace peare {

bool Qnx6Module::hasHeader(const fs::ByteStorePtr& image) {
    return fs::Qnx6Reader::hasHeader(image);
}

bool Qnx6Module::hasPrefix(const QByteArray& data) {
    return fs::Qnx6Reader::hasPrefix(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
}

ModulePtr Qnx6Module::open(const fs::ByteStorePtr& image, const QString& name,
                          const QString& subPath) {
    auto module = peare::makeUnique<Qnx6Module>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::QNX6;
    auto reader = std::make_shared<fs::Qnx6Reader>(image);
    if (!reader->valid() || !reader->validateDirectory(subPath.toStdString())) {
        module->info_.error = reader->valid() ? QStringLiteral("Invalid QNX 6 directory")
                                              : QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::QNX6,
                 QStringLiteral("QNX6_FILE"), QStringLiteral("QNX6_DIR"), module->resources_);
    for (ResourceEntry& entry : module->resources_) {
        if (entry.type != QStringLiteral("QNX6_SYMLINK")) continue;
        const QString path = subPath.isEmpty() ? entry.name : subPath + QLatin1Char('/') + entry.name;
        entry.content = reader->openFile(path.toStdString());
    }
    return ModulePtr(std::move(module));
}

ModulePtr Qnx6Module::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

#include "Jffs2Module.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/Jffs2Reader.h"
#include "../fs/QFileByteStore.h"

namespace peare {

bool Jffs2Module::hasHeader(const fs::ByteStorePtr& image) {
    return fs::Jffs2Reader::hasHeader(image);
}

bool Jffs2Module::hasPrefix(const QByteArray& data) {
    return fs::Jffs2Reader::hasPrefix(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
}

ModulePtr Jffs2Module::open(const fs::ByteStorePtr& image, const QString& name,
                            const QString& subPath) {
    auto module = peare::makeUnique<Jffs2Module>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::JFFS2;
    module->info_.description = QStringLiteral("JFFS2 volume");
    auto reader = std::make_shared<fs::Jffs2Reader>(image);
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::JFFS2,
                 QStringLiteral("JFFS2_FILE"), QStringLiteral("JFFS2_DIR"), module->resources_);
    return ModulePtr(std::move(module));
}

ModulePtr Jffs2Module::open(const QString& path) {
    return open(std::make_shared<fs::QFileByteStore>(path), path);
}

}  // namespace peare

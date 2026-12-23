#include "CsoModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/CsoReader.h"
#include "../fs/Iso9660Reader.h"
#include "../fs/UdfReader.h"

#include <cstring>

namespace peare {

ModulePtr CsoModule::open(const fs::ByteStorePtr& file, const QString& sourceName,
                         const QString& subPath) {
    auto module = peare::makeUnique<CsoModule>();
    std::uint8_t magic[4] = {};
    const bool zso = file && file->readExactlyChecked(0, magic, 4) &&
                     std::memcmp(magic, "ZISO", 4) == 0;
    const ModuleFormat format = zso ? ModuleFormat::ZSO : ModuleFormat::CSO;
    module->info_.filePath = sourceName;
    module->info_.format = format;
    module->info_.description = zso ? QStringLiteral("ZSO compressed ISO image")
                                   : QStringLiteral("CSO compressed ISO image");
    std::string error;
    const auto disc = fs::openCso(file, &error);
    if (!disc) {
        module->info_.error = QString::fromStdString(error);
        return ModulePtr(std::move(module));
    }
    std::shared_ptr<fs::UdfReader> udf = std::make_shared<fs::UdfReader>(disc);
    if (udf->valid()) {
        module->fs_ = udf;
    } else {
        std::shared_ptr<fs::Iso9660Reader> iso = std::make_shared<fs::Iso9660Reader>(disc);
        if (!iso->valid()) {
            module->info_.error = QStringLiteral("The compressed payload is not a supported ISO 9660 or UDF image: %1")
                .arg(QString::fromStdString(iso->error()));
            return ModulePtr(std::move(module));
        }
        module->fs_ = iso;
    }
    buildFsLevel(*module->fs_, disc, subPath.toStdString(), format,
                 QStringLiteral("CSO_FILE"), QStringLiteral("CSO_DIR"), module->resources_);
    return ModulePtr(std::move(module));
}

}  // namespace peare

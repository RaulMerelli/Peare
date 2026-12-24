#include "DaxModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/DaxReader.h"
#include "../fs/Iso9660Reader.h"
#include "../fs/UdfReader.h"

namespace peare {

ModulePtr DaxModule::open(const fs::ByteStorePtr& file, const QString& sourceName,
                          const QString& subPath) {
    auto module = peare::makeUnique<DaxModule>();
    module->info_.filePath = sourceName;
    module->info_.format = ModuleFormat::DAX;
    module->info_.description = QStringLiteral("DAX compressed ISO image");
    std::string error;
    const auto disc = fs::openDax(file, &error);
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
    buildFsLevel(*module->fs_, disc, subPath.toStdString(), ModuleFormat::DAX,
                 QStringLiteral("DAX_FILE"), QStringLiteral("DAX_DIR"), module->resources_);
    return ModulePtr(std::move(module));
}

}  // namespace peare

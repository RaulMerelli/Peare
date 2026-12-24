#include "AmigaVolumeModule.h"
#include "Compat.h"
#include "FsLevel.h"
#include "../fs/AmigaFsReader.h"
#include "../fs/AmigaSfsReader.h"
#include "../fs/Pfs3Reader.h"

namespace peare {

ModulePtr AmigaVolumeModule::open(const fs::ByteStorePtr& image, const QString& name, const QString& subPath) {
    auto module = peare::makeUnique<AmigaVolumeModule>();
    module->info_.filePath = name;
    module->info_.format = ModuleFormat::AMIGA_VOLUME;
    fs::DiscFileSystemPtr reader;
    const std::uint32_t pfsSectorSize = fs::Pfs3Reader::detectSectorSize(image);
    const std::uint32_t sfsBlockSize = fs::AmigaSfsReader::detectBlockSize(image);
    if (sfsBlockSize)
        reader = std::make_shared<fs::AmigaSfsReader>(image);
    else if (pfsSectorSize)
        reader = std::make_shared<fs::Pfs3Reader>(image, pfsSectorSize);
    else
        reader = std::make_shared<fs::AmigaFsReader>(image, fs::AmigaFsReader::detectBlockSize(image));
    if (!reader->valid()) {
        module->info_.error = QString::fromStdString(reader->error());
        return ModulePtr(std::move(module));
    }
    module->info_.description = QString::fromStdString(reader->friendlyName());
    module->fs_ = reader;
    buildFsLevel(*reader, image, subPath.toStdString(), ModuleFormat::AMIGA_VOLUME,
                 QStringLiteral("AMIGA_FILE"), QStringLiteral("AMIGA_DIR"), module->resources_,
                 [reader](const std::string& path) { return reader->openFile(path); });
    return ModulePtr(std::move(module));
}

}  // namespace peare

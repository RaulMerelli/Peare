#include "ModuleFactory.h"
#include "Compat.h"

#include "PeFileModule.h"
#include "PeImageModule.h"
#include "UpxModule.h"
#include "NeModule.h"
#include "LxModule.h"
#include "LeModule.h"
#include "XexModule.h"
#include "XbeModule.h"
#include "XuizModule.h"
#include "LivePirsModule.h"
#include "ConModule.h"
#include "Os2PackModule.h"
#include "Os2EaModule.h"
#include "SzddModule.h"
#include "KwajModule.h"
#include "XbcompressModule.h"
#include "NsisModule.h"
#include "GzipModule.h"
#include "XzModule.h"
#include "Bzip2Module.h"
#include "LzipModule.h"
#include "LzmaModule.h"
#include "ZstdModule.h"
#include "BrotliModule.h"
#include "Lz4FrameModule.h"
#include "ArModule.h"
#include "DebModule.h"
#include "RpmModule.h"
#include "ChmModule.h"
#include "ArjModule.h"
#include "AceModule.h"
#include "AlzModule.h"
#include "EggModule.h"
#include "XarModule.h"
#include "CpioModule.h"
#include "UnixCompressModule.h"
#include "UuencodeModule.h"
#include "XxencodeModule.h"
#include "YencModule.h"
#include "IhexModule.h"
#include "SrecModule.h"
#include "Sbl1Module.h"
#include "ElfFirmwareModule.h"
#include "UefiFirmwareVolumeModule.h"
#include "Sims3PackModule.h"
#include "SymbianSisModule.h"
#include "TiTxtModule.h"
#include "TekHexModule.h"
#include "Ascii85Module.h"
#include "BtoaModule.h"
#include "AsciiHexModule.h"
#include "Base64Module.h"
#include "Base32Module.h"
#include "Base16Module.h"
#include "Z85Module.h"
#include "QuotedPrintableModule.h"
#include "LhaModule.h"
#include "PeaModule.h"
#include "SevenZipModule.h"
#include "Rar4Module.h"
#include "Rar5Module.h"
#include "ResxModule.h"
#include "DotNetResourcesModule.h"
#include "CueBinModule.h"
#include "CabModule.h"
#include "RawDiskModule.h"
#include "AndroidSuperModule.h"
#include "XnbModule.h"
#include "DxbcModule.h"
#include "NupModule.h"
#include "XdbfModule.h"
#include "FloppyImageModule.h"
#include "AdzModule.h"
#include "ImzModule.h"
#include "FfuModule.h"
#include "ZipModule.h"
#include "UnrealPakModule.h"
#include "TarModule.h"
#include "WpiModule.h"
#include "AsarModule.h"
#include "VbkModule.h"
#include "Ps3PupModule.h"
#include "WadModule.h"
#include "ZpaqModule.h"
#include "MtfModule.h"
#include "MdfMdsModule.h"
#include "ParallelsModule.h"
#include "TiaProjectModule.h"
#include "WinCcProjectModule.h"
#include "Ps2RomdirModule.h"
#include "MsiModule.h"
#include "ResourceForkModule.h"
#include "AppleForkModule.h"
#include "MacBinaryModule.h"
#include "BinHexModule.h"
#include "QuakePakModule.h"
#include "BlakHoleModule.h"
#include "NarcModule.h"
#include "MsgModule.h"
#include "PlayReadyXapModule.h"
#include "EAppxModule.h"
#include "SiemensImgModule.h"
#include "SiemensAdonisModule.h"
#include "SiemensFwfModule.h"
#include "SiemensFsfModule.h"
#include "wince/WinceRomModule.h"
#include "IsoModule.h"
#include "IszModule.h"
#include "DaaModule.h"
#include "WimModule.h"
#include "TibxModule.h"
#include "TibModule.h"
#include "FatModule.h"
#include "LittleFsModule.h"
#include "SpiffsModule.h"
#include "Jffs2Module.h"
#include "ErofsModule.h"
#include "F2fsModule.h"
#include "Dc42Module.h"
#include "DartModule.h"
#include "TwoImgModule.h"
#include "MinixModule.h"
#include "ProDosModule.h"
#include "PascalModule.h"
#include "CpmModule.h"
#include "AppleDosModule.h"
#include "AcornDfsModule.h"
#include "WatfordDfsModule.h"
#include "AdfsModule.h"
#include "RomFsModule.h"
#include "SysvBfsModule.h"
#include "BeFsModule.h"
#include "ReFsModule.h"
#include "Qnx4Module.h"
#include "Qnx6Module.h"
#include "JffsModule.h"
#include "UdfModule.h"
#include "UfsModule.h"
#include "ExFatModule.h"
#include "VmdkModule.h"
#include "VhdModule.h"
#include "VdiModule.h"
#include "QcowModule.h"
#include "QedModule.h"
#include "CowModule.h"
#include "CsoModule.h"
#include "DaxModule.h"
#include "NrgModule.h"
#include "DmsModule.h"
#include "BochsModule.h"
#include "CloopModule.h"
#include "SparseBundleModule.h"
#include "../fs/CloopDisk.h"
#include "../fs/SparseBundleDisk.h"
#include "../fs/SparseImageDisk.h"
#include "../fs/HdxDisk.h"
#include "../fs/NhdDisk.h"
#include "VhdxModule.h"
#include "SdiModule.h"
#include "XvaModule.h"
#include "SwapModule.h"
#include "LvmModule.h"
#include "LinuxRaidModule.h"
#include "DynamicDiskModule.h"
#include "ExtModule.h"
#include "NtfsModule.h"
#include "XfsModule.h"
#include "JfsModule.h"
#include "Jfs2Module.h"
#include "HpfsModule.h"
#include "SquashFsModule.h"
#include "CramFsModule.h"
#include "HfsPlusModule.h"
#include "HfsModule.h"
#include "MfsModule.h"
#include "AmigaVolumeModule.h"
#include "DmgModule.h"
#include "BtrfsModule.h"
#include "RegistryModule.h"
#include "BootConfigModule.h"

#include "../fs/AndroidSparseStore.h"
#include "../fs/AmigaFsReader.h"
#include "../fs/AmigaRdb.h"
#include "../fs/AcronisRestoredStore.h"
#include "../fs/AndroidSuperStore.h"
#include "../fs/LinuxRaid.h"
#include "../fs/DynamicDisk.h"
#include "../fs/PartitionTable.h"
#include "../fs/FloppyImage.h"
#include "../fs/QFileByteStore.h"

#include <QFile>
#include <cstdio>
#include <QFileInfo>
#include <limits>
#include <cstring>
#include <utility>

namespace peare {
namespace {

class DetectedModule final : public IModule {
public:
    explicit DetectedModule(ModuleInfo info)
        : info_(std::move(info))
    {
    }

    const ModuleInfo& info() const noexcept override { return info_; }

private:
    ModuleInfo info_;
};

ModuleInfo detect(const QString& filePath)
{
    const ModuleFormatInfo detected = ModuleFormatDetector::detectFile(filePath);
    ModuleInfo info;
    info.filePath = filePath;
    info.format = detected.format;
    info.description = detected.description;
    info.headerOffset = detected.headerOffset;
    info.error = detected.error;
    return info;
}

bool isEncryptedAppFamily(ModuleFormat format)
{
    return format == ModuleFormat::EAPPX || format == ModuleFormat::EMSIX ||
           format == ModuleFormat::EAPPXBUNDLE || format == ModuleFormat::EMSIXBUNDLE;
}

bool isZipFamily(ModuleFormat format)
{
    return format == ModuleFormat::ZIP || format == ModuleFormat::APPX ||
           format == ModuleFormat::MSIX || format == ModuleFormat::APPXBUNDLE ||
           format == ModuleFormat::XAP || format == ModuleFormat::ANDROID_APK;
}

bool usesPositionedArchiveReader(ModuleFormat format)
{
    if (format == ModuleFormat::TWOIMG || format == ModuleFormat::DART || format == ModuleFormat::DC42 || format == ModuleFormat::F2FS || format == ModuleFormat::Erofs || format == ModuleFormat::MINIX || format == ModuleFormat::PRODOS || format == ModuleFormat::PASCAL || format == ModuleFormat::CPM || format == ModuleFormat::HFS || format == ModuleFormat::HFSPLUS || format == ModuleFormat::MFS || format == ModuleFormat::AMIGA_VOLUME ||
        format == ModuleFormat::APPLE_DOS ||
        format == ModuleFormat::ACORN_DFS ||
        format == ModuleFormat::WATFORD_DFS ||
        format == ModuleFormat::ADFS ||
        format == ModuleFormat::ROMFS || format == ModuleFormat::SYSV_BFS ||
        format == ModuleFormat::BEFS ||
        format == ModuleFormat::REFS ||
        format == ModuleFormat::QNX4 || format == ModuleFormat::QNX6) return true;
    return format == ModuleFormat::CHM || format == ModuleFormat::AR || format == ModuleFormat::ARJ || format == ModuleFormat::XAR || format == ModuleFormat::SIMS3PACK || format == ModuleFormat::SYMBIAN_SIS || format == ModuleFormat::ASAR || format == ModuleFormat::VEEAM_VBK || format == ModuleFormat::LITTLEFS || format == ModuleFormat::SPIFFS || format == ModuleFormat::JFFS2 || format == ModuleFormat::JFFS ||
        format == ModuleFormat::CPIO || format == ModuleFormat::RAR4 ||
        format == ModuleFormat::RAR5 ||
        format == ModuleFormat::CAB || format == ModuleFormat::LHA ||
        format == ModuleFormat::PMA ||
        format == ModuleFormat::TAR || format == ModuleFormat::UNREAL_PAK ||
        format == ModuleFormat::BLAKHOLE ||
        format == ModuleFormat::UNIX_COMPRESS ||
        format == ModuleFormat::MOTOROLA_SREC ||
        format == ModuleFormat::SBL1 ||
        format == ModuleFormat::ELF_FIRMWARE ||
        format == ModuleFormat::UEFI_FIRMWARE_VOLUME ||
        format == ModuleFormat::TI_TXT ||
        format == ModuleFormat::TEKTRONIX_HEX ||
        format == ModuleFormat::ASCII85 ||
        format == ModuleFormat::BTOA ||
        format == ModuleFormat::ASCIIHEX ||
        format == ModuleFormat::BASE64 ||
        format == ModuleFormat::BASE32 ||
        format == ModuleFormat::BASE16 ||
        format == ModuleFormat::Z85 ||
        format == ModuleFormat::QUOTED_PRINTABLE ||
        format == ModuleFormat::GZIP || format == ModuleFormat::XZ ||
        format == ModuleFormat::BZIP2 || format == ModuleFormat::LZIP ||
        format == ModuleFormat::LZMA ||
        format == ModuleFormat::ZSTD ||
        format == ModuleFormat::BROTLI ||
        format == ModuleFormat::LZ4 ||
        format == ModuleFormat::RPM ||
        format == ModuleFormat::WAD || format == ModuleFormat::WPI ||
        format == ModuleFormat::XNB ||
        format == ModuleFormat::DXBC ||
        format == ModuleFormat::NUP ||
        format == ModuleFormat::XDBF ||
        format == ModuleFormat::FLOPPY_IMAGE ||
        isZipFamily(format) || isEncryptedAppFamily(format);
}

bool isPlayReadyXapFile(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) &&
           PlayReadyXapModule::isHeader(file.read(0x20));
}

bool hasAdzExtension(const QString& sourceName)
{
    return QFileInfo(sourceName).suffix().compare(QStringLiteral("adz"),
                                                  Qt::CaseInsensitive) == 0;
}

bool hasAscii85Extension(const QString& sourceName)
{
    const QString suffix = QFileInfo(sourceName).suffix();
    return suffix.compare(QStringLiteral("a85"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("ascii85"), Qt::CaseInsensitive) == 0;
}

bool hasAsciiHexExtension(const QString& sourceName)
{
    const QString suffix = QFileInfo(sourceName).suffix();
    return suffix.compare(QStringLiteral("ahx"), Qt::CaseInsensitive) == 0 ||
           suffix.compare(QStringLiteral("asciihex"), Qt::CaseInsensitive) == 0;
}

ModulePtr openTextEncodingIfValid(const fs::ByteStorePtr& source,
                                  const QString& sourceName)
{
    if (Base64Module::hasExtension(sourceName)) {
        ModulePtr module = Base64Module::open(source, sourceName);
        if (module && module->info().isValid()) return module;
    }
    if (Base32Module::hasExtension(sourceName)) {
        ModulePtr module = Base32Module::open(source, sourceName);
        if (module && module->info().isValid()) return module;
    }
    if (Base16Module::hasExtension(sourceName)) {
        ModulePtr module = Base16Module::open(source, sourceName);
        if (module && module->info().isValid()) return module;
    }
    if (Z85Module::hasExtension(sourceName)) {
        ModulePtr module = Z85Module::open(source, sourceName);
        if (module && module->info().isValid()) return module;
    }
    if (QuotedPrintableModule::hasExtension(sourceName)) {
        ModulePtr module = QuotedPrintableModule::open(source, sourceName);
        if (module && module->info().isValid()) return module;
    }
    return ModulePtr();
}

ModulePtr openSparseImageStore(const fs::ByteStorePtr& source, const QString& name)
{
    std::string error;
    const auto image = fs::openSparseImage(source, &error);
    if (image) return RawDiskModule::open(image, name, ModuleFormat::SPARSEIMAGE);
    ModuleInfo info;
    info.filePath = name;
    info.format = ModuleFormat::SPARSEIMAGE;
    info.error = QString::fromStdString(error);
    return peare::makeUnique<DetectedModule>(std::move(info));
}

ModulePtr openHdxStore(const fs::ByteStorePtr& source, const QString& name)
{
    std::string error;
    const auto image = fs::openHdxDisk(source, &error);
    if (image) return RawDiskModule::open(image, name, ModuleFormat::HDX);
    ModuleInfo info;
    info.filePath = name;
    info.format = ModuleFormat::HDX;
    info.error = QString::fromStdString(error);
    return peare::makeUnique<DetectedModule>(std::move(info));
}

ModulePtr openNhdStore(const fs::ByteStorePtr& source, const QString& name)
{
    std::string error;
    fs::NhdGeometry geometry;
    const auto image = fs::openNhdDisk(source, &geometry, &error);
    if (image) return RawDiskModule::open(image, name, ModuleFormat::NHD, &geometry);
    ModuleInfo info;
    info.filePath = name;
    info.format = ModuleFormat::NHD;
    info.error = QString::fromStdString(error);
    return peare::makeUnique<DetectedModule>(std::move(info));
}

} // namespace

ModulePtr ModuleFactory::open(const QString& filePath, const QByteArray& tibxPrivateKey,
                              const QString& tibxKeyPassphrase)
{
    if (RpmModule::hasSupportedExtension(filePath)) return RpmModule::open(filePath);
    return openWithPassword(filePath, QString(), tibxPrivateKey, tibxKeyPassphrase);
}

ModulePtr ModuleFactory::openWithPassword(const QString& filePath, const QString& password,
                                          const QByteArray& tibxPrivateKey, const QString& tibxKeyPassphrase)
{
    if (WinCcProjectModule::hasProjectFile(filePath)) return WinCcProjectModule::open(filePath);
    if (TiaProjectModule::hasProjectFile(filePath)) return TiaProjectModule::open(filePath);
    if (fs::isSparseBundle(filePath)) return SparseBundleModule::open(filePath);
    if (RpmModule::hasSupportedExtension(filePath)) return RpmModule::open(filePath);
    if (DebModule::hasSupportedExtension(filePath)) return DebModule::open(filePath);
    ModulePtr encoded = openTextEncodingIfValid(
        std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (encoded) return encoded;
    ModuleInfo info = detect(filePath);
    if (info.format == ModuleFormat::Unknown && hasAscii85Extension(filePath))
        return Ascii85Module::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::Unknown && hasAsciiHexExtension(filePath))
        return AsciiHexModule::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::Unknown && Base64Module::hasExtension(filePath))
        return Base64Module::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::Unknown && Base32Module::hasExtension(filePath))
        return Base32Module::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::Unknown && TarModule::hasEmptyArchiveName(filePath)) {
        ModulePtr empty = TarModule::openEmpty(std::make_shared<fs::QFileByteStore>(filePath), filePath);
        if (empty) return empty;
    }
    if (info.format == ModuleFormat::RPM) return RpmModule::open(filePath);
    if (info.format == ModuleFormat::CHM) return ChmModule::open(filePath);
    if (info.format == ModuleFormat::GZIP && hasAdzExtension(filePath))
        return AdzModule::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::ANDROID_SPARSE) {
        fs::ByteStorePtr source = std::make_shared<fs::QFileByteStore>(filePath);
        std::string error;
        fs::ByteStorePtr image = fs::AndroidSparseStore::open(source, &error);
        if (!image) {
            info.error = QString::fromStdString(error);
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        ModulePtr super = AndroidSuperModule::open(image, filePath);
        if (super->info().isValid()) return super;
        return RawDiskModule::open(image, filePath, ModuleFormat::ANDROID_SPARSE);
    }
    if (info.format == ModuleFormat::ANDROID_SUPER)
        return AndroidSuperModule::open(std::make_shared<fs::QFileByteStore>(filePath),
                                        filePath);
    if (info.format == ModuleFormat::Unknown && LzmaModule::hasExtension(filePath))
        return LzmaModule::open(filePath);
    if (info.format == ModuleFormat::Unknown && BrotliModule::hasSupportedExtension(filePath))
        return BrotliModule::open(filePath);
    if (info.format == ModuleFormat::Unknown &&
        QFileInfo(filePath).suffix().compare(QStringLiteral("zpaq"), Qt::CaseInsensitive) == 0)
        return ZpaqModule::open(filePath, password);
    if (!info.isValid()) return peare::makeUnique<DetectedModule>(std::move(info));
    if (info.format == ModuleFormat::PEA) return PeaModule::open(filePath, password);
    if (info.format == ModuleFormat::BLAKHOLE)
        return BlakHoleModule::open(filePath, password);
    if (info.format == ModuleFormat::RAR4) return Rar4Module::open(filePath, password);
    if (info.format == ModuleFormat::RAR5) return Rar5Module::open(filePath, password);
    if (usesPositionedArchiveReader(info.format)) {
        auto source = std::make_shared<fs::QFileByteStore>(filePath);
        if (!source->validate()) {
            info.error = QStringLiteral("Could not open the archive as a positioned byte source");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        return open(source, filePath, QString(), password, tibxPrivateKey, tibxKeyPassphrase);
    }
    if (info.format == ModuleFormat::PE) {
        ModulePtr sfx = SevenZipModule::openSfx(
            std::make_shared<fs::QFileByteStore>(filePath), filePath, password);
        if (sfx) return sfx;
        std::unique_ptr<UpxModule> upx = UpxModule::open(filePath);
        if (upx) return ModulePtr(upx.release());
        auto fileModule = PeFileModule::open(filePath);
        if (fileModule->info().isValid()) return fileModule;

        // Some XEX-extracted DLLs are memory images rather than normal PE files.
        // Retry with direct RVA addressing before reporting the static-layout error.
        auto imageModule = PeImageModule::openFile(filePath);
        if (imageModule->info().isValid()) return imageModule;
        return fileModule;
    }
    if (info.format == ModuleFormat::NE) return NeModule::open(filePath);
    if (info.format == ModuleFormat::LE) return LeModule::open(filePath);
    if (info.format == ModuleFormat::LX) return LxModule::open(filePath);
    if (info.format == ModuleFormat::XEX) return XexModule::open(filePath);
    if (info.format == ModuleFormat::XDBF) return XdbfModule::open(filePath);
    if (info.format == ModuleFormat::XBE) return XbeModule::open(filePath);
    if (info.format == ModuleFormat::XUIZ) return XuizModule::open(filePath);
    if (info.format == ModuleFormat::LIVE_PIRS) return LivePirsModule::open(filePath);
    if (info.format == ModuleFormat::CON) return ConModule::open(filePath);
    if (info.format == ModuleFormat::OS2_PACK) return Os2PackModule::open(filePath);
    if (info.format == ModuleFormat::OS2_EA) return Os2EaModule::open(filePath);
    if (info.format == ModuleFormat::SZDD) return SzddModule::open(filePath);
    if (info.format == ModuleFormat::KWAJ) return KwajModule::open(filePath);
    if (info.format == ModuleFormat::XBCOMPRESS) return XbcompressModule::open(filePath);
    if (info.format == ModuleFormat::NSIS) return NsisModule::open(filePath, info.headerOffset);
    if (info.format == ModuleFormat::GZIP) return GzipModule::open(filePath);
    if (info.format == ModuleFormat::XZ) return XzModule::open(filePath);
    if (info.format == ModuleFormat::BZIP2) return Bzip2Module::open(filePath);
    if (info.format == ModuleFormat::LZIP) return LzipModule::open(filePath);
    if (info.format == ModuleFormat::LZMA) return LzmaModule::open(filePath);
    if (info.format == ModuleFormat::ZSTD) return ZstdModule::open(filePath);
    if (info.format == ModuleFormat::BROTLI) return BrotliModule::open(filePath);
    if (info.format == ModuleFormat::LZ4) return Lz4FrameModule::open(filePath);
    if (info.format == ModuleFormat::AR) return ArModule::open(filePath);
    if (info.format == ModuleFormat::ARJ)
        return ArjModule::open(filePath, password, info.headerOffset);
    if (info.format == ModuleFormat::ACE) return AceModule::open(filePath, password);
    if (info.format == ModuleFormat::ALZ) return AlzModule::open(filePath, password);
    if (info.format == ModuleFormat::EGG) return EggModule::open(filePath, password);
    if (info.format == ModuleFormat::XAR) return XarModule::open(filePath);
    if (info.format == ModuleFormat::CPIO) return CpioModule::open(filePath);
    if (info.format == ModuleFormat::UNIX_COMPRESS) return UnixCompressModule::open(filePath);
    if (info.format == ModuleFormat::UUE) return UuencodeModule::open(filePath);
    if (info.format == ModuleFormat::XXE) return XxencodeModule::open(filePath);
    if (info.format == ModuleFormat::YENC) return YencModule::open(filePath);
    if (info.format == ModuleFormat::INTEL_HEX) return IhexModule::open(filePath);
    if (info.format == ModuleFormat::MOTOROLA_SREC) return SrecModule::open(filePath);
    if (info.format == ModuleFormat::SBL1) return Sbl1Module::open(filePath);
    if (info.format == ModuleFormat::ELF_FIRMWARE) return ElfFirmwareModule::open(filePath);
    if (info.format == ModuleFormat::UEFI_FIRMWARE_VOLUME)
        return UefiFirmwareVolumeModule::open(filePath);
    if (info.format == ModuleFormat::SIMS3PACK) return Sims3PackModule::open(filePath);
    if (info.format == ModuleFormat::SYMBIAN_SIS) return SymbianSisModule::open(filePath);
    if (info.format == ModuleFormat::TI_TXT) return TiTxtModule::open(filePath);
    if (info.format == ModuleFormat::TEKTRONIX_HEX) return TekHexModule::open(filePath);
    if (info.format == ModuleFormat::ASCII85) return Ascii85Module::open(filePath);
    if (info.format == ModuleFormat::BTOA) return BtoaModule::open(filePath);
    if (info.format == ModuleFormat::ASCIIHEX) return AsciiHexModule::open(filePath);
    if (info.format == ModuleFormat::BASE64) return Base64Module::open(filePath);
    if (info.format == ModuleFormat::BASE32) return Base32Module::open(filePath);
    if (info.format == ModuleFormat::BASE16) return Base16Module::open(filePath);
    if (info.format == ModuleFormat::Z85)
        return Z85Module::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::QUOTED_PRINTABLE) return QuotedPrintableModule::open(filePath);
    if (info.format == ModuleFormat::LHA || info.format == ModuleFormat::PMA)
        return LhaModule::open(filePath);
    if (info.format == ModuleFormat::SEVEN_ZIP) return SevenZipModule::open(filePath, password);
    if (info.format == ModuleFormat::RAR4) return Rar4Module::open(filePath, password);
    if (info.format == ModuleFormat::RAR5) return Rar5Module::open(filePath, password);
    if (info.format == ModuleFormat::RESX) return ResxModule::open(filePath);
    if (info.format == ModuleFormat::DOTNET_RESOURCES)
        return DotNetResourcesModule::open(filePath);
    if (info.format == ModuleFormat::CUE_BIN) {
        return CueBinModule::open(filePath);
    }
    if (info.format == ModuleFormat::CAB) return CabModule::open(filePath);
    if (isEncryptedAppFamily(info.format)) return EAppxModule::open(filePath);
    if (info.format == ModuleFormat::XAP && isPlayReadyXapFile(filePath))
        return PlayReadyXapModule::open(filePath);
    if (isZipFamily(info.format)) return ZipModule::open(filePath);
    if (info.format == ModuleFormat::TAR) return TarModule::open(filePath);
    if (info.format == ModuleFormat::WPI) return WpiModule::open(filePath);
    if (info.format == ModuleFormat::ASAR) return AsarModule::open(filePath);
    if (info.format == ModuleFormat::VEEAM_VBK) return VbkModule::open(filePath);
    if (info.format == ModuleFormat::PS3_PUP) return Ps3PupModule::open(filePath);
    if (info.format == ModuleFormat::WAD) return WadModule::open(filePath);
    if (info.format == ModuleFormat::ZPAQ) return ZpaqModule::open(filePath, password);
    if (info.format == ModuleFormat::MTF) return MtfModule::open(filePath);
    if (info.format == ModuleFormat::MDF_MDS) return MdfMdsModule::open(filePath);
    if (info.format == ModuleFormat::PARALLELS_HDD) return ParallelsModule::open(filePath);
    if (info.format == ModuleFormat::PS2_ROMDIR) return Ps2RomdirModule::open(filePath);
    if (info.format == ModuleFormat::MSI) return MsiModule::open(filePath);
    if (info.format == ModuleFormat::MSG) return MsgModule::open(filePath);
    if (info.format == ModuleFormat::MAC_RESOURCE_FORK)
        return ResourceForkModule::open(filePath);
    if (info.format == ModuleFormat::APPLE_SINGLE)
        return AppleForkModule::open(filePath);
    if (info.format == ModuleFormat::APPLE_DOUBLE)
        return AppleForkModule::open(filePath);
    if (info.format == ModuleFormat::MAC_BINARY)
        return MacBinaryModule::open(filePath);
    if (info.format == ModuleFormat::BINHEX) return BinHexModule::open(filePath);
    if (info.format == ModuleFormat::QUAKE_PAK) return QuakePakModule::open(filePath);
    if (info.format == ModuleFormat::NARC) return NarcModule::open(filePath);
    if (info.format == ModuleFormat::WINCE_ROM) return WinceRomModule::open(filePath);
    if (info.format == ModuleFormat::FFU) return FfuModule::open(filePath);
    if (info.format == ModuleFormat::RAW_DISK) return RawDiskModule::open(filePath);
    if (info.format == ModuleFormat::FLOPPY_IMAGE) return FloppyImageModule::open(filePath);
    if (info.format == ModuleFormat::SIEMENS_IMG) return SiemensImgModule::open(filePath);
    if (info.format == ModuleFormat::SIEMENS_ADONIS) return SiemensAdonisModule::open(filePath);
    if (info.format == ModuleFormat::SIEMENS_FWF) return SiemensFwfModule::open(filePath);
    if (info.format == ModuleFormat::SIEMENS_FSF) return SiemensFsfModule::open(filePath);
    if (info.format == ModuleFormat::ISO9660) return IsoModule::open(filePath);
    if (info.format == ModuleFormat::ISZ) return IszModule::open(filePath, password);
    if (info.format == ModuleFormat::CSO || info.format == ModuleFormat::ZSO)
        return CsoModule::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::DAX)
        return DaxModule::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::NRG)
        return NrgModule::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::AMIGA_DMS) return DmsModule::open(filePath, password);
    if (info.format == ModuleFormat::DAA) return DaaModule::open(filePath, password);
    if (info.format == ModuleFormat::WIM) return WimModule::open(filePath);
    if (info.format == ModuleFormat::TIBX) return TibxModule::open(filePath, password, tibxPrivateKey, tibxKeyPassphrase);
    if (info.format == ModuleFormat::TIB) return TibModule::open(filePath, password);
    if (info.format == ModuleFormat::LITTLEFS) return LittleFsModule::open(filePath);
    if (info.format == ModuleFormat::SPIFFS) return SpiffsModule::open(filePath);
    if (info.format == ModuleFormat::JFFS2) return Jffs2Module::open(filePath);
    if (info.format == ModuleFormat::Erofs) return ErofsModule::open(filePath);
    if (info.format == ModuleFormat::F2FS) return F2fsModule::open(filePath);
    if (info.format == ModuleFormat::DC42) return Dc42Module::open(filePath);
    if (info.format == ModuleFormat::DART) return DartModule::open(filePath);
    if (info.format == ModuleFormat::TWOIMG) return TwoImgModule::open(filePath);
    if (info.format == ModuleFormat::MINIX) return MinixModule::open(filePath);
    if (info.format == ModuleFormat::PRODOS) return ProDosModule::open(filePath);
    if (info.format == ModuleFormat::PASCAL) return PascalModule::open(filePath);
    if (info.format == ModuleFormat::CPM) return CpmModule::open(filePath);
    if (info.format == ModuleFormat::HFS) return HfsModule::open(filePath);
    if (info.format == ModuleFormat::MFS) return MfsModule::open(filePath);
    if (info.format == ModuleFormat::AMIGA_VOLUME)
        return AmigaVolumeModule::open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::APPLE_DOS) return AppleDosModule::open(filePath);
    if (info.format == ModuleFormat::WATFORD_DFS) return WatfordDfsModule::open(filePath);
    if (info.format == ModuleFormat::ADFS) return AdfsModule::open(filePath);
    if (info.format == ModuleFormat::ACORN_DFS) return AcornDfsModule::open(filePath);
    if (info.format == ModuleFormat::ROMFS) return RomFsModule::open(filePath);
    if (info.format == ModuleFormat::SYSV_BFS) return SysvBfsModule::open(filePath);
    if (info.format == ModuleFormat::BEFS) return BeFsModule::open(filePath);
    if (info.format == ModuleFormat::REFS) return ReFsModule::open(filePath);
    if (info.format == ModuleFormat::QNX4) return Qnx4Module::open(filePath);
    if (info.format == ModuleFormat::QNX6) return Qnx6Module::open(filePath);
    if (info.format == ModuleFormat::JFFS) return JffsModule::open(filePath);
    if (info.format == ModuleFormat::FAT) return FatModule::open(filePath);
    if (info.format == ModuleFormat::UDF) return UdfModule::open(filePath);
    if (info.format == ModuleFormat::UFS) return UfsModule::open(filePath);
    if (info.format == ModuleFormat::EXFAT) return ExFatModule::open(filePath);
    if (info.format == ModuleFormat::VMDK) return VmdkModule::open(filePath);
    if (info.format == ModuleFormat::VHD) return VhdModule::open(filePath);
    if (info.format == ModuleFormat::VDI) return VdiModule::open(filePath);
    if (info.format == ModuleFormat::QCOW || info.format == ModuleFormat::QCOW2)
        return QcowModule::open(filePath);
    if (info.format == ModuleFormat::QED) return QedModule::open(filePath);
    if (info.format == ModuleFormat::COW) return CowModule::open(filePath);
    if (info.format == ModuleFormat::BOCHS) return BochsModule::open(filePath);
    if (info.format == ModuleFormat::CLOOP) return CloopModule::open(filePath);
    if (info.format == ModuleFormat::SPARSEIMAGE || info.format == ModuleFormat::HDX || info.format == ModuleFormat::NHD)
        return open(std::make_shared<fs::QFileByteStore>(filePath), filePath);
    if (info.format == ModuleFormat::VHDX) return VhdxModule::open(filePath);
    if (info.format == ModuleFormat::SDI) return SdiModule::open(filePath);
    if (info.format == ModuleFormat::XVA) return XvaModule::open(filePath);
    if (info.format == ModuleFormat::SWAP) return SwapModule::open(filePath);
    if (info.format == ModuleFormat::LVM) return LvmModule::open(filePath);
    if (info.format == ModuleFormat::LINUX_RAID) return LinuxRaidModule::open(filePath);
    if (info.format == ModuleFormat::DYNAMIC_DISK) return DynamicDiskModule::open(filePath);
    if (info.format == ModuleFormat::EXT) return ExtModule::open(filePath);
    if (info.format == ModuleFormat::NTFS) return NtfsModule::open(filePath);
    if (info.format == ModuleFormat::XFS) return XfsModule::open(filePath);
    if (info.format == ModuleFormat::JFS) return JfsModule::open(filePath);
    if (info.format == ModuleFormat::HPFS) return HpfsModule::open(filePath);
    if (info.format == ModuleFormat::SQUASHFS) return SquashFsModule::open(filePath);
    if (info.format == ModuleFormat::CRAMFS) return CramFsModule::open(filePath);
    if (info.format == ModuleFormat::HFSPLUS) return HfsPlusModule::open(filePath);
    if (info.format == ModuleFormat::DMG) return DmgModule::open(filePath);
    if (info.format == ModuleFormat::BTRFS) return BtrfsModule::open(filePath);
    if (info.format == ModuleFormat::REGISTRY) {
        ModulePtr bcd = BootConfigModule::open(filePath);
        if (bcd->info().isValid()) return bcd;
        return RegistryModule::open(filePath);
    }
    return peare::makeUnique<DetectedModule>(std::move(info));
}

ModulePtr ModuleFactory::open(const QString& physicalPath, const QString& logicalName,
                              const QString& password, const QByteArray& tibxPrivateKey, const QString& tibxKeyPassphrase)
{
    if (RpmModule::hasSupportedExtension(logicalName))
        return RpmModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (DebModule::hasSupportedExtension(logicalName))
        return DebModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    const ModuleFormatInfo detected = ModuleFormatDetector::detectFile(physicalPath);
    if (detected.format == ModuleFormat::CSO || detected.format == ModuleFormat::ZSO)
        return CsoModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::DAX)
        return DaxModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::QED) return QedModule::open(physicalPath);
    if (detected.format == ModuleFormat::COW) return CowModule::open(physicalPath);
    if (detected.format == ModuleFormat::BOCHS) return BochsModule::open(physicalPath);
    if (detected.format == ModuleFormat::CLOOP) return CloopModule::open(physicalPath);
    if (detected.format == ModuleFormat::SPARSEIMAGE || detected.format == ModuleFormat::HDX || detected.format == ModuleFormat::NHD)
        return open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::LITTLEFS)
        return LittleFsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::SPIFFS)
        return SpiffsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::JFFS2)
        return Jffs2Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::Erofs)
        return ErofsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::F2FS)
        return F2fsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::DC42)
        return Dc42Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::DART)
        return DartModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::TWOIMG)
        return TwoImgModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::MINIX)
        return MinixModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::PRODOS)
        return ProDosModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::PASCAL)
        return PascalModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::CPM)
        return CpmModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::HFSPLUS)
        return HfsPlusModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::HFS)
        return HfsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::MFS)
        return MfsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::AMIGA_VOLUME)
        return AmigaVolumeModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::APPLE_DOS)
        return AppleDosModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::WATFORD_DFS)
        return WatfordDfsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::ACORN_DFS)
        return AcornDfsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::ROMFS)
        return RomFsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::SYSV_BFS)
        return SysvBfsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::BEFS)
        return BeFsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::REFS)
        return ReFsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::QNX4)
        return Qnx4Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::QNX6)
        return Qnx6Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::JFFS)
        return JffsModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::PE) {
        ModulePtr sfx = SevenZipModule::openSfx(
            std::make_shared<fs::QFileByteStore>(physicalPath), logicalName, password);
        if (sfx) return sfx;
    }
    if (detected.format == ModuleFormat::Unknown && TarModule::hasEmptyArchiveName(logicalName)) {
        ModulePtr empty = TarModule::openEmpty(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
        if (empty) return empty;
    }
    if (detected.format == ModuleFormat::RPM)
        return RpmModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::CHM)
        return ChmModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::GZIP && hasAdzExtension(logicalName))
        return AdzModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::Unknown && LzmaModule::hasExtension(logicalName))
        return LzmaModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::Unknown &&
        BrotliModule::hasSupportedExtension(logicalName))
        return BrotliModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (QFileInfo(logicalName).suffix().compare(QStringLiteral("imz"), Qt::CaseInsensitive) == 0 &&
        (isZipFamily(detected.format) || detected.format == ModuleFormat::FLOPPY_IMAGE))
        return ImzModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (FloppyImageModule::hasSupportedExtension(logicalName) &&
        fs::floppyGeometryForCapacity(QFileInfo(physicalPath).size()).valid() &&
        (detected.format == ModuleFormat::Unknown || detected.format == ModuleFormat::FAT))
        return FloppyImageModule::open(physicalPath, logicalName);

    if (detected.format == ModuleFormat::PS3_PUP)
        return Ps3PupModule::open(physicalPath);
    if (detected.format == ModuleFormat::NSIS)
        return NsisModule::open(physicalPath, detected.headerOffset);
    if (detected.format == ModuleFormat::RAR4)
        return Rar4Module::open(physicalPath, password);
    if (detected.format == ModuleFormat::RAR5)
        return Rar5Module::open(physicalPath, password);
    if (detected.format == ModuleFormat::XAP && isPlayReadyXapFile(physicalPath))
        return PlayReadyXapModule::open(physicalPath);

    if (detected.format != ModuleFormat::SZDD &&
        detected.format != ModuleFormat::KWAJ &&
        detected.format != ModuleFormat::XBCOMPRESS &&
        detected.format != ModuleFormat::NSIS &&
        detected.format != ModuleFormat::GZIP &&
        detected.format != ModuleFormat::XZ &&
        detected.format != ModuleFormat::BZIP2 &&
        detected.format != ModuleFormat::LZIP &&
        detected.format != ModuleFormat::LZMA &&
        detected.format != ModuleFormat::ZSTD &&
        detected.format != ModuleFormat::BROTLI &&
        detected.format != ModuleFormat::LZ4 &&
        detected.format != ModuleFormat::AR &&
        detected.format != ModuleFormat::ARJ &&
        detected.format != ModuleFormat::XAR &&
        detected.format != ModuleFormat::SIMS3PACK &&
        detected.format != ModuleFormat::SYMBIAN_SIS &&
        detected.format != ModuleFormat::CPIO &&
        detected.format != ModuleFormat::UNIX_COMPRESS &&
        detected.format != ModuleFormat::UUE &&
        detected.format != ModuleFormat::XXE &&
        detected.format != ModuleFormat::YENC &&
        detected.format != ModuleFormat::INTEL_HEX &&
        detected.format != ModuleFormat::MOTOROLA_SREC &&
        detected.format != ModuleFormat::SBL1 &&
        detected.format != ModuleFormat::ELF_FIRMWARE &&
        detected.format != ModuleFormat::UEFI_FIRMWARE_VOLUME &&
        detected.format != ModuleFormat::TI_TXT &&
        detected.format != ModuleFormat::TEKTRONIX_HEX &&
        detected.format != ModuleFormat::ASCII85 &&
        detected.format != ModuleFormat::BTOA &&
        detected.format != ModuleFormat::ASCIIHEX &&
        detected.format != ModuleFormat::BASE64 &&
        detected.format != ModuleFormat::BASE32 &&
        detected.format != ModuleFormat::BASE16 &&
        detected.format != ModuleFormat::Z85 &&
        detected.format != ModuleFormat::QUOTED_PRINTABLE &&
        detected.format != ModuleFormat::LHA &&
        detected.format != ModuleFormat::SEVEN_ZIP &&
        detected.format != ModuleFormat::CAB &&
        !isZipFamily(detected.format) &&
        !isEncryptedAppFamily(detected.format) &&
        detected.format != ModuleFormat::TAR &&
        detected.format != ModuleFormat::ASAR &&
        detected.format != ModuleFormat::VEEAM_VBK &&
        detected.format != ModuleFormat::WINCE_ROM &&
        detected.format != ModuleFormat::XUIZ &&
        detected.format != ModuleFormat::SIEMENS_IMG &&
        detected.format != ModuleFormat::SIEMENS_ADONIS &&
        detected.format != ModuleFormat::SIEMENS_FWF &&
        detected.format != ModuleFormat::SIEMENS_FSF &&
        detected.format != ModuleFormat::OS2_EA &&
        detected.format != ModuleFormat::RESX)
        return password.isNull() && tibxPrivateKey.isEmpty() && tibxKeyPassphrase.isNull()
            ? open(physicalPath) : openWithPassword(physicalPath, password, tibxPrivateKey, tibxKeyPassphrase);

    QFile file(physicalPath);
    if (!file.open(QIODevice::ReadOnly)) {
        ModuleInfo info;
        info.filePath = logicalName;
        info.format = detected.format;
        info.description = detected.description;
        info.headerOffset = detected.headerOffset;
        info.error = file.errorString();
        return peare::makeUnique<DetectedModule>(std::move(info));
    }

    // ZIP already has a positioned reader. Keep it lazy instead of copying the
    // complete archive merely because it came from a temporary embedded source.
    if (isEncryptedAppFamily(detected.format)) return EAppxModule::open(physicalPath);
    if (isZipFamily(detected.format))
        return ZipModule::open(physicalPath, logicalName);
    if (detected.format == ModuleFormat::ASAR)
        return AsarModule::open(physicalPath, logicalName);
    if (detected.format == ModuleFormat::VEEAM_VBK)
        return VbkModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::GZIP)
        return GzipModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::XZ)
        return XzModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::BZIP2)
        return Bzip2Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::LZIP)
        return LzipModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::LZMA)
        return LzmaModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::ZSTD)
        return ZstdModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::BROTLI)
        return BrotliModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::LZ4)
        return Lz4FrameModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::ARJ)
        return ArjModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName,
                               password, detected.headerOffset);
    if (detected.format == ModuleFormat::ACE)
        return AceModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName,
                               password);
    if (detected.format == ModuleFormat::ALZ)
        return AlzModule::open(physicalPath, logicalName, password);
    if (detected.format == ModuleFormat::EGG)
        return EggModule::open(physicalPath, logicalName, password);
    if (detected.format == ModuleFormat::XAR)
        return XarModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::SIMS3PACK)
        return Sims3PackModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::SYMBIAN_SIS)
        return SymbianSisModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::LHA)
        return LhaModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::CAB)
        return CabModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::SEVEN_ZIP)
        return SevenZipModule::open(std::make_shared<fs::QFileByteStore>(physicalPath),
                                    logicalName, password);
    if (detected.format == ModuleFormat::INTEL_HEX)
        return IhexModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::MOTOROLA_SREC)
        return SrecModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::SBL1)
        return Sbl1Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::ELF_FIRMWARE)
        return ElfFirmwareModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::UEFI_FIRMWARE_VOLUME)
        return UefiFirmwareVolumeModule::open(
            std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::TI_TXT)
        return TiTxtModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::TEKTRONIX_HEX)
        return TekHexModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::ASCII85)
        return Ascii85Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::BTOA)
        return BtoaModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::ASCIIHEX)
        return AsciiHexModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::BASE64)
        return Base64Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::BASE32)
        return Base32Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::BASE16)
        return Base16Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::Z85)
        return Z85Module::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);
    if (detected.format == ModuleFormat::QUOTED_PRINTABLE)
        return QuotedPrintableModule::open(std::make_shared<fs::QFileByteStore>(physicalPath), logicalName);

    const QByteArray data = file.readAll();
    if (detected.format == ModuleFormat::XBCOMPRESS)
        return XbcompressModule::open(data, logicalName);
    if (detected.format == ModuleFormat::NSIS)
        return NsisModule::open(data, logicalName, detected.headerOffset);
    if (detected.format == ModuleFormat::XUIZ)
        return XuizModule::open(data, logicalName);
    if (detected.format == ModuleFormat::SIEMENS_IMG)
        return SiemensImgModule::open(data, logicalName);
    if (detected.format == ModuleFormat::SIEMENS_ADONIS)
        return SiemensAdonisModule::open(data, logicalName);
    if (detected.format == ModuleFormat::SIEMENS_FWF)
        return SiemensFwfModule::open(data, logicalName);
    if (detected.format == ModuleFormat::SIEMENS_FSF)
        return SiemensFsfModule::open(data, logicalName);
    if (detected.format == ModuleFormat::OS2_EA)
        return Os2EaModule::open(data, logicalName);
    if (detected.format == ModuleFormat::RESX)
        return ResxModule::open(data, logicalName);
    if (detected.format == ModuleFormat::GZIP)
        return GzipModule::open(data, logicalName);
    if (detected.format == ModuleFormat::XZ)
        return XzModule::open(data, logicalName);
    if (detected.format == ModuleFormat::BZIP2)
        return Bzip2Module::open(data, logicalName);
    if (detected.format == ModuleFormat::ZSTD)
        return ZstdModule::open(data, logicalName);
    if (detected.format == ModuleFormat::BROTLI)
        return BrotliModule::open(data, logicalName);
    if (detected.format == ModuleFormat::LZ4)
        return Lz4FrameModule::open(data, logicalName);
    if (detected.format == ModuleFormat::AR)
        return ArModule::open(data, logicalName);
    if (detected.format == ModuleFormat::ARJ)
        return ArjModule::open(data, logicalName, password, detected.headerOffset);
    if (detected.format == ModuleFormat::ACE)
        return AceModule::open(data, logicalName, password);
    if (detected.format == ModuleFormat::ALZ)
        return AlzModule::open(data, logicalName, password);
    if (detected.format == ModuleFormat::EGG)
        return EggModule::open(data, logicalName, password);
    if (detected.format == ModuleFormat::XAR)
        return XarModule::open(data, logicalName);
    if (detected.format == ModuleFormat::SIMS3PACK)
        return Sims3PackModule::open(data, logicalName);
    if (detected.format == ModuleFormat::SYMBIAN_SIS)
        return SymbianSisModule::open(data, logicalName);
    if (detected.format == ModuleFormat::CPIO)
        return CpioModule::open(data, logicalName);
    if (detected.format == ModuleFormat::UNIX_COMPRESS)
        return UnixCompressModule::open(data, logicalName);
    if (detected.format == ModuleFormat::UUE)
        return UuencodeModule::open(data, logicalName);
    if (detected.format == ModuleFormat::XXE)
        return XxencodeModule::open(data, logicalName);
    if (detected.format == ModuleFormat::YENC)
        return YencModule::open(data, logicalName);
    if (detected.format == ModuleFormat::INTEL_HEX)
        return IhexModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (detected.format == ModuleFormat::SBL1)
        return Sbl1Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (detected.format == ModuleFormat::UEFI_FIRMWARE_VOLUME)
        return UefiFirmwareVolumeModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (detected.format == ModuleFormat::TI_TXT)
        return TiTxtModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (detected.format == ModuleFormat::TEKTRONIX_HEX)
        return TekHexModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (detected.format == ModuleFormat::ASCII85)
        return Ascii85Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (detected.format == ModuleFormat::BTOA)
        return BtoaModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (detected.format == ModuleFormat::ASCIIHEX)
        return AsciiHexModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (detected.format == ModuleFormat::LHA)
        return LhaModule::open(data, logicalName);
    if (detected.format == ModuleFormat::SEVEN_ZIP)
        return SevenZipModule::open(data, logicalName, password);
    if (detected.format == ModuleFormat::CAB)
        return CabModule::open(data, logicalName);
    if (detected.format == ModuleFormat::TAR)
        return TarModule::open(data, logicalName);
    if (detected.format == ModuleFormat::PS3_PUP)
        return Ps3PupModule::open(data, logicalName);
    if (detected.format == ModuleFormat::WINCE_ROM)
        return WinceRomModule::open(data, logicalName);
    if (detected.format == ModuleFormat::FFU)
        return FfuModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    return SzddModule::open(data, logicalName);
}

ModulePtr ModuleFactory::openParts(const std::vector<std::pair<fs::ByteStorePtr, QString> >& parts,
                                   const QString& password, const QByteArray& tibxPrivateKey, const QString& tibxKeyPassphrase,
                                   std::uint64_t veeamRestorePoint)
{
    if (parts.empty() || !parts[0].first) return ModulePtr();
    if (parts.size() == 1) return veeamRestorePoint ? ModulePtr() : open(parts[0].first, parts[0].second, QString(), password, tibxPrivateKey, tibxKeyPassphrase);
    ModulePtr aixJfs2 = Jfs2Module::openParts(parts);
    if (aixJfs2) return aixJfs2;
    if (!veeamRestorePoint && ErofsModule::hasHeader(parts[0].first)) return ErofsModule::openParts(parts);
    if (!veeamRestorePoint && F2fsModule::hasHeader(parts[0].first)) return F2fsModule::openParts(parts);
    bool hasVbm = false;
    bool hasVeeamStorage = false;
    for (const auto& part : parts) {
        if (QFileInfo(part.second).suffix().compare(QStringLiteral("vbm"), Qt::CaseInsensitive) == 0) {
            hasVbm = true;
        } else if (part.first && !hasVeeamStorage) {
            const std::vector<std::uint8_t> bytes = part.first->readRange(0, 0x110);
            const QByteArray header(reinterpret_cast<const char*>(bytes.data()), int(bytes.size()));
            hasVeeamStorage = VbkModule::hasHeader(header);
        }
    }
    if (hasVbm && hasVeeamStorage) return VbkModule::openParts(parts, parts[0].second, veeamRestorePoint);
    if (veeamRestorePoint) return ModulePtr();
    const std::vector<std::uint8_t> head = parts[0].first->readRange(0, 0x110);
    const QByteArray header(reinterpret_cast<const char*>(head.data()), static_cast<int>(head.size()));
    const ModuleFormat format = ModuleFormatDetector::detectBuffer(header).format;
    if (format == ModuleFormat::VEEAM_VBK) return VbkModule::openParts(parts, parts[0].second);
    if (format == ModuleFormat::DAA) return DaaModule::openParts(parts, parts[0].second, password);
    if (format == ModuleFormat::WIM) {
        std::vector<fs::ByteStorePtr> stores;
        stores.reserve(parts.size());
        for (const auto& part : parts) stores.push_back(part.first);
        return WimModule::open(stores, parts[0].second);
    }
    if (format == ModuleFormat::ISZ) return IszModule::openParts(parts, password);
    if (format == ModuleFormat::ZPAQ) return ZpaqModule::openParts(parts, password);
    if (format == ModuleFormat::Unknown &&
        (QFileInfo(parts[0].second).suffix().compare(QStringLiteral("zpaq"), Qt::CaseInsensitive) == 0 ||
         parts[0].second.contains(QStringLiteral(".zpaq."), Qt::CaseInsensitive)))
        return ZpaqModule::openParts(parts, password);
    if (format == ModuleFormat::TIBX)
        return TibxModule::openParts(parts, parts[0].second, password, tibxPrivateKey, tibxKeyPassphrase);
    if (format == ModuleFormat::TIB && parts.size() == 2 && head.size() >= 8 &&
        head[6] == 1 && head[7] == 0)
        return TibModule::openMac(parts[0].first, parts[1].first, parts[0].second, parts[1].second);
    if (format == ModuleFormat::TIB)
        return TibModule::openParts(parts, password);
    return ModulePtr();
}

ModulePtr ModuleFactory::open(const fs::ByteStorePtr& disc, const QString& sourceName,
                              const QString& subPath, const QString& password, const QByteArray& tibxPrivateKey,
                              const QString& tibxKeyPassphrase)
{
    return openStore(disc, sourceName, subPath, password, tibxPrivateKey,
                     tibxKeyPassphrase, true);
}

ModulePtr ModuleFactory::openStore(const fs::ByteStorePtr& disc, const QString& sourceName,
                                   const QString& subPath, const QString& password,
                                   const QByteArray& tibxPrivateKey, const QString& tibxKeyPassphrase,
                                   bool allowBufferFallback)
{
    ModulePtr winCcProject = WinCcProjectModule::openStore(disc, sourceName, subPath);
    if (winCcProject) return winCcProject;
    ModulePtr tiaProject = TiaProjectModule::openStore(disc, sourceName, subPath);
    if (tiaProject) return tiaProject;
    const auto restored = std::dynamic_pointer_cast<fs::AcronisRestoredStore>(disc);
    if (restored) return open(restored->original(), sourceName, subPath, password, tibxPrivateKey, tibxKeyPassphrase);
    if (!disc) {
        ModuleInfo info;
        info.filePath = sourceName;
        info.error = QStringLiteral("Null byte source");
        return peare::makeUnique<DetectedModule>(std::move(info));
    }
    if (ReFsModule::hasHeader(disc)) return ReFsModule::open(disc, sourceName, subPath);
    std::uint8_t signature[4];
    if (disc->readExactlyChecked(0, signature, sizeof(signature)) &&
        std::memcmp(signature, "sprs", sizeof(signature)) == 0)
        return openSparseImageStore(disc, sourceName);
    std::uint8_t hdxSignature[8];
    if (disc->readExactlyChecked(0, hdxSignature, sizeof(hdxSignature)) &&
        fs::hasHdxPrefix(hdxSignature, sizeof(hdxSignature)))
        return openHdxStore(disc, sourceName);
    std::uint8_t nhdSignature[15];
    if (disc->readExactlyChecked(0, nhdSignature, sizeof(nhdSignature)) &&
        fs::hasNhdPrefix(nhdSignature, sizeof(nhdSignature)))
        return openNhdStore(disc, sourceName);
    ModulePtr encoded = openTextEncodingIfValid(disc, sourceName);
    if (encoded) return encoded;
    if (disc->capacity() >= 2048 && disc->capacity() % 512 == 0) {
        std::vector<std::uint8_t> boot(12);
        if (!disc->readExactlyChecked(0, boot.data(), static_cast<int>(boot.size()))) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.error = QStringLiteral("Cannot read source header");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        if (std::memcmp(boot.data(), "DOS", 3) == 0 && (boot[3] & 0xF8) == 0) {
            if (disc->capacity() == 901120 || disc->capacity() == 1802240)
                return FloppyImageModule::open(disc, sourceName, subPath);
            if (fs::AmigaFsReader::detectBlockSize(disc))
                return AmigaVolumeModule::open(disc, sourceName, subPath);
        }
    }
    if (subPath.isEmpty() && RpmModule::hasSupportedExtension(sourceName))
        return RpmModule::open(disc, sourceName);
    if (subPath.isEmpty() && DebModule::hasSupportedExtension(sourceName))
        return DebModule::open(disc, sourceName);
    // Cheap header peek (covers ISO's descriptor at 0x8001, and the UDF volume
    // recognition sequence which can extend past 0x9000 on bridge discs).
    if (disc->capacity() < 0) {
        ModuleInfo info;
        info.filePath = sourceName;
        info.error = QStringLiteral("Invalid source size");
        return peare::makeUnique<DetectedModule>(std::move(info));
    }
    if (UnrealPakModule::hasFooter(*disc))
        return UnrealPakModule::open(disc, sourceName, password);
    std::vector<std::uint8_t> head(static_cast<std::size_t>(
        std::min<std::int64_t>(disc->capacity(), 0x14000)));
    if (!head.empty() && !disc->readExactlyChecked(0, head.data(), static_cast<int>(head.size()))) {
        std::vector<std::uint8_t> boot(static_cast<std::size_t>(
            std::min<std::int64_t>(disc->capacity(), 512)));
        if (!boot.empty() && disc->readExactlyChecked(0, boot.data(), static_cast<int>(boot.size()))) {
            const QByteArray prefix(reinterpret_cast<const char*>(boot.data()), static_cast<int>(boot.size()));
            const ModuleFormat format = ModuleFormatDetector::detectBuffer(prefix).format;
            if (format == ModuleFormat::FAT) return FatModule::open(disc, sourceName, subPath);
            if (format == ModuleFormat::EXFAT) return ExFatModule::open(disc, sourceName, subPath);
        }
        ModuleInfo info;
        info.filePath = sourceName;
        info.error = QStringLiteral("Cannot read source header");
        return peare::makeUnique<DetectedModule>(std::move(info));
    }
    const QByteArray header(reinterpret_cast<const char*>(head.data()),
                            static_cast<int>(head.size()));
    ModuleFormatInfo detected = ModuleFormatDetector::detectBuffer(header);
    if (header.startsWith("MZ") && detected.format == ModuleFormat::PE) {
        const std::int64_t scanSize = std::min<std::int64_t>(disc->capacity(), 16 * 1024 * 1024);
        if (scanSize > static_cast<std::int64_t>(header.size())) {
            std::vector<std::uint8_t> executablePrefix(static_cast<std::size_t>(scanSize));
            if (disc->readExactlyChecked(0, executablePrefix.data(), static_cast<int>(scanSize))) {
                const ModuleFormatInfo nested = ModuleFormatDetector::detectNestedBuffer(
                    QByteArray(reinterpret_cast<const char*>(executablePrefix.data()),
                               static_cast<int>(executablePrefix.size())));
                if (nested.format == ModuleFormat::ARJ && nested.headerOffset > 0)
                    detected = nested;
            }
        }
    }
    if ((detected.format == ModuleFormat::Unknown || detected.format == ModuleFormat::RAW_DISK) &&
        disc->cheapRandomAccess() && fs::isCloopDisk(disc)) detected.format = ModuleFormat::CLOOP;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && Qnx6Module::hasHeader(disc))
        detected.format = ModuleFormat::QNX6;
    if ((detected.format == ModuleFormat::Unknown ||
         (detected.format == ModuleFormat::FLOPPY_IMAGE && disc->capacity() != 901120 &&
          disc->capacity() != 1802240)) && header.startsWith("DOS") &&
        fs::AmigaFsReader::detectBlockSize(disc))
        detected.format = ModuleFormat::AMIGA_VOLUME;
    if (detected.format == ModuleFormat::Unknown && fs::hasAmigaRdbPrefix(head.data(), head.size()))
        detected.format = ModuleFormat::RAW_DISK;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && ErofsModule::hasHeader(disc))
        detected.format = ModuleFormat::Erofs;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && F2fsModule::hasHeader(disc))
        detected.format = ModuleFormat::F2FS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && Dc42Module::hasHeader(disc))
        detected.format = ModuleFormat::DC42;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && DartModule::hasHeader(disc))
        detected.format = ModuleFormat::DART;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && MinixModule::hasHeader(disc))
        detected.format = ModuleFormat::MINIX;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && ProDosModule::hasHeader(disc))
        detected.format = ModuleFormat::PRODOS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && PascalModule::hasHeader(disc))
        detected.format = ModuleFormat::PASCAL;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() &&
        AppleDosModule::hasHeader(disc)) detected.format = ModuleFormat::APPLE_DOS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() &&
        AdfsModule::hasHeader(disc)) detected.format = ModuleFormat::ADFS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && CpmModule::hasHeader(disc))
        detected.format = ModuleFormat::CPM;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && HfsModule::hasHeader(disc))
        detected.format = ModuleFormat::HFS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() && MfsModule::hasHeader(disc))
        detected.format = ModuleFormat::MFS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() &&
        WatfordDfsModule::hasHeader(disc)) detected.format = ModuleFormat::WATFORD_DFS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() &&
        AcornDfsModule::hasHeader(disc)) detected.format = ModuleFormat::ACORN_DFS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() &&
        LittleFsModule::hasAlternateHeader(disc))
        detected.format = ModuleFormat::LITTLEFS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() &&
        SpiffsModule::hasHeader(disc))
        detected.format = ModuleFormat::SPIFFS;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() &&
        Jffs2Module::hasHeader(disc))
        detected.format = ModuleFormat::JFFS2;
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() &&
        JffsModule::hasHeader(disc))
        detected.format = ModuleFormat::JFFS;
    if (detected.format == ModuleFormat::Unknown && header.size() >= 512 &&
        quint8(header[510]) == 0x55 && quint8(header[511]) == 0xAA &&
        fs::hasMbrOrGptPartitionTable(disc))
        detected.format = ModuleFormat::RAW_DISK;
    if (detected.format == ModuleFormat::PE) {
        ModulePtr sfx = SevenZipModule::openSfx(disc, sourceName, password);
        if (sfx) return sfx;
    }
    if (detected.format == ModuleFormat::Unknown && hasAscii85Extension(sourceName))
        return Ascii85Module::open(disc, sourceName);
    if (detected.format == ModuleFormat::Unknown && hasAsciiHexExtension(sourceName))
        return AsciiHexModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::Unknown && Base64Module::hasExtension(sourceName))
        return Base64Module::open(disc, sourceName);
    if (detected.format == ModuleFormat::Unknown && Base32Module::hasExtension(sourceName))
        return Base32Module::open(disc, sourceName);
    if (detected.format == ModuleFormat::Unknown) {
        ModulePtr empty = TarModule::openEmpty(disc, sourceName, subPath);
        if (empty) return empty;
    }
    if (!subPath.isEmpty() && detected.format == ModuleFormat::TIBX)
        return TibxModule::open(disc, sourceName, subPath, password, tibxPrivateKey, tibxKeyPassphrase);
    if (!subPath.isEmpty() && detected.format == ModuleFormat::TIB)
        return TibModule::open(disc, sourceName, subPath, password);
    if (detected.format == ModuleFormat::PE) {
        if (disc->capacity() > std::numeric_limits<int>::max()) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.format = detected.format;
            info.description = detected.description;
            info.error = QStringLiteral("Embedded PE file is too large to parse in memory");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(disc->capacity()));
        if (!bytes.empty() && !disc->readExactlyChecked(0, bytes.data(), static_cast<int>(bytes.size()))) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.format = detected.format;
            info.description = detected.description;
            info.error = QStringLiteral("Cannot read embedded PE file");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        const QByteArray data(reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()));
        std::unique_ptr<UpxModule> upx = UpxModule::open(data, sourceName);
        if (upx) return ModulePtr(upx.release());
        ModulePtr fileModule = PeFileModule::open(data, sourceName);
        if (fileModule->info().isValid()) return fileModule;
        ModulePtr imageModule = PeImageModule::open(data, sourceName);
        if (imageModule->info().isValid()) return imageModule;
        return fileModule;
    }
    if (RpmModule::hasSupportedExtension(sourceName)) return RpmModule::open(disc, sourceName);
    if (DebModule::hasSupportedExtension(sourceName)) return DebModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::RPM) return RpmModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::CHM) return ChmModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::GZIP && hasAdzExtension(sourceName))
        return AdzModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::ANDROID_SPARSE) {
        std::string error;
        fs::ByteStorePtr image = fs::AndroidSparseStore::open(disc, &error);
        if (!image) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.format = ModuleFormat::ANDROID_SPARSE;
            info.description = detected.description;
            info.error = QString::fromStdString(error);
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        ModulePtr super = AndroidSuperModule::open(image, sourceName);
        if (super->info().isValid()) return super;
        return RawDiskModule::open(image, sourceName, ModuleFormat::ANDROID_SPARSE);
    }
    if (detected.format == ModuleFormat::ANDROID_SUPER)
        return AndroidSuperModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::XNB)
        return XnbModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::DXBC)
        return DxbcModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::NUP)
        return NupModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::XDBF)
        return XdbfModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::Unknown && LzmaModule::hasExtension(sourceName))
        return LzmaModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::Unknown &&
        BrotliModule::hasSupportedExtension(sourceName))
        return BrotliModule::open(disc, sourceName);
    if (QFileInfo(sourceName).suffix().compare(QStringLiteral("imz"), Qt::CaseInsensitive) == 0 &&
        isZipFamily(detected.format))
        return ImzModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::Unknown && disc->cheapRandomAccess() &&
        disc->capacity() > header.size()) {
        const std::vector<std::uint8_t> sfxHead = disc->readRange(0, 1024 * 1024 + 7);
        const QByteArray sfxHeader(reinterpret_cast<const char*>(sfxHead.data()),
                                   static_cast<int>(sfxHead.size()));
        const ModuleFormatInfo sfxDetected = ModuleFormatDetector::detectBuffer(sfxHeader);
        if (sfxDetected.format == ModuleFormat::RAR4 ||
            sfxDetected.format == ModuleFormat::RAR5)
            detected = sfxDetected;
    }

    // Check IMG footers before payload signatures so ProSave wrappers remain visible.
    // Skip the tail read for sequential or compressed stores.
    const bool imgCandidate = sourceName.endsWith(QStringLiteral(".img"),
                                                   Qt::CaseInsensitive) ||
                              detected.format == ModuleFormat::WINCE_ROM;
    if (imgCandidate && disc->capacity() >= 4 && disc->cheapRandomAccess()) {
        const std::vector<std::uint8_t> imgTail = disc->readRange(disc->capacity() - 4, 4);
        if (imgTail.size() == 4) {
            const std::uint32_t magic = std::uint32_t(imgTail[0]) |
                (std::uint32_t(imgTail[1]) << 8) | (std::uint32_t(imgTail[2]) << 16) |
                (std::uint32_t(imgTail[3]) << 24);
            if (magic == 0x03031998U) {
                if (disc->capacity() > std::numeric_limits<int>::max()) {
                    ModuleInfo info;
                    info.filePath = sourceName;
                    info.format = ModuleFormat::SIEMENS_IMG;
                    info.description = QStringLiteral("Siemens ProSave IMG firmware archive");
                    info.error = QStringLiteral("Embedded Siemens IMG is too large to materialise");
                    return peare::makeUnique<DetectedModule>(std::move(info));
                }
                const std::vector<std::uint8_t> all = disc->readAll();
                return SiemensImgModule::open(
                    QByteArray(reinterpret_cast<const char*>(all.data()), int(all.size())),
                    sourceName);
            }
        }
    }

    if (FloppyImageModule::hasSupportedExtension(sourceName) &&
        fs::floppyGeometryForCapacity(disc->capacity()).valid() &&
        (detected.format == ModuleFormat::Unknown || detected.format == ModuleFormat::FAT))
        return FloppyImageModule::open(disc, sourceName, subPath);

    if (detected.format == ModuleFormat::WINCE_ROM)
        return WinceRomModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::FFU)
        return FfuModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::XAP && PlayReadyXapModule::isHeader(header.left(0x20)))
        return PlayReadyXapModule::open(disc, sourceName);
    if (isZipFamily(detected.format))
        return ZipModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::GZIP)
        return GzipModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::XZ)
        return XzModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::BZIP2)
        return Bzip2Module::open(disc, sourceName);
    if (detected.format == ModuleFormat::ZSTD)
        return ZstdModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::BROTLI)
        return BrotliModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::LZ4)
        return Lz4FrameModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::LHA)
        return LhaModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::CAB)
        return CabModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::SEVEN_ZIP)
        return SevenZipModule::open(disc, sourceName, password);
    if (detected.format == ModuleFormat::SIEMENS_FSF)
        return SiemensFsfModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::SIEMENS_ADONIS) {
        if (disc->capacity() > std::numeric_limits<int>::max()) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.format = ModuleFormat::SIEMENS_ADONIS;
            info.description = QStringLiteral("Siemens ADONIS / SMART_OS flat ARM image");
            info.error = QStringLiteral("Embedded Siemens ADONIS image is too large to materialise");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        const std::vector<std::uint8_t> all = disc->readAll();
        return SiemensAdonisModule::open(
            QByteArray(reinterpret_cast<const char*>(all.data()), int(all.size())), sourceName);
    }
    if (detected.format == ModuleFormat::SIEMENS_FWF) {
        if (disc->capacity() > std::numeric_limits<int>::max()) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.format = ModuleFormat::SIEMENS_FWF;
            info.description = QStringLiteral("Siemens FWF OMS firmware archive");
            info.error = QStringLiteral("Embedded Siemens FWF is too large to materialise");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        const std::vector<std::uint8_t> all = disc->readAll();
        return SiemensFwfModule::open(
            QByteArray(reinterpret_cast<const char*>(all.data()), int(all.size())), sourceName);
    }
    if (disc->capacity() >= 512 && disc->cheapRandomAccess()) {
        const std::vector<std::uint8_t> tail = disc->readRange(disc->capacity() - 512, 512);
        if (tail.size() >= 4 && std::memcmp(tail.data(), "koly", 4) == 0)
            return DmgModule::open(disc, sourceName);
    }
    if (fs::hasDynamicDiskMetadata(disc)) return DynamicDiskModule::open(disc, sourceName);
    if (fs::hasLinuxRaidSuperblock(disc)) return LinuxRaidModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::ISO9660) return IsoModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::ISZ)
        return IszModule::open(disc, sourceName, subPath, password);
    if (detected.format == ModuleFormat::CSO || detected.format == ModuleFormat::ZSO)
        return CsoModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::DAX)
        return DaxModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::NRG)
        return NrgModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::AMIGA_DMS) {
        if (disc->capacity() > std::numeric_limits<int>::max()) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.format = ModuleFormat::AMIGA_DMS;
            info.error = QStringLiteral("DMS archive is too large to materialise");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        const std::vector<std::uint8_t> bytes = disc->readAll();
        return DmsModule::open(QByteArray(reinterpret_cast<const char*>(bytes.data()),
                                            int(bytes.size())), sourceName, password);
    }
    if (detected.format == ModuleFormat::DAA)
        return DaaModule::open(disc, sourceName, password, subPath);
    if (detected.format == ModuleFormat::RAR4)
        return Rar4Module::open(disc, sourceName, password);
    if (detected.format == ModuleFormat::RAR5)
        return Rar5Module::open(disc, sourceName, password);
    if (detected.format == ModuleFormat::AR)
        return ArModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::ARJ)
        return ArjModule::open(disc, sourceName, password, detected.headerOffset);
    if (detected.format == ModuleFormat::ACE)
        return AceModule::open(disc, sourceName, password);
    if (detected.format == ModuleFormat::ALZ)
        return AlzModule::open(disc, sourceName, password);
    if (detected.format == ModuleFormat::EGG)
        return EggModule::open(disc, sourceName, password);
    if (detected.format == ModuleFormat::XAR)
        return XarModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::SIMS3PACK)
        return Sims3PackModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::SYMBIAN_SIS)
        return SymbianSisModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::VEEAM_VBK)
        return VbkModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::WIM) return WimModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::TIBX) return TibxModule::open(disc, sourceName, subPath, password, tibxPrivateKey, tibxKeyPassphrase);
    if (detected.format == ModuleFormat::TIB) return TibModule::open(disc, sourceName, subPath, password);
    if (detected.format == ModuleFormat::LITTLEFS) return LittleFsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::SPIFFS) return SpiffsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::JFFS2) return Jffs2Module::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::Erofs) return ErofsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::F2FS) return F2fsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::DC42) return Dc42Module::open(disc, sourceName);
    if (detected.format == ModuleFormat::DART) return DartModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::TWOIMG) return TwoImgModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::MINIX) return MinixModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::PRODOS) return ProDosModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::PASCAL) return PascalModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::CPM) return CpmModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::HFS) return HfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::MFS) return MfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::AMIGA_VOLUME) return AmigaVolumeModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::APPLE_DOS)
        return AppleDosModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::WATFORD_DFS)
        return WatfordDfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::ADFS)
        return AdfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::ACORN_DFS)
        return AcornDfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::ROMFS) return RomFsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::SYSV_BFS) return SysvBfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::BEFS) return BeFsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::REFS) return ReFsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::QNX4) return Qnx4Module::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::QNX6) return Qnx6Module::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::JFFS) return JffsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::FAT) return FatModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::UDF) return UdfModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::UFS) return UfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::EXFAT) return ExFatModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::VMDK) return VmdkModule::open(disc, sourceName);
    if (isEncryptedAppFamily(detected.format)) return EAppxModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::TAR)
        return TarModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::CPIO)
        return CpioModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::UNIX_COMPRESS)
        return UnixCompressModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::LZIP)
        return LzipModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::LZMA)
        return LzmaModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::UUE) {
        if (disc->capacity() > std::numeric_limits<int>::max()) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.format = ModuleFormat::UUE;
            info.description = QStringLiteral("UUencoded file");
            info.error = QStringLiteral("UUencoded input is too large to materialise");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        const std::vector<std::uint8_t> all = disc->readAll();
        return UuencodeModule::open(
            QByteArray(reinterpret_cast<const char*>(all.data()), int(all.size())), sourceName);
    }
    if (detected.format == ModuleFormat::XXE) {
        if (disc->capacity() > std::numeric_limits<int>::max()) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.format = ModuleFormat::XXE;
            info.description = QStringLiteral("XXencoded file");
            info.error = QStringLiteral("XXencoded input is too large to materialise");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        const std::vector<std::uint8_t> all = disc->readAll();
        return XxencodeModule::open(
            QByteArray(reinterpret_cast<const char*>(all.data()), int(all.size())), sourceName);
    }
    if (detected.format == ModuleFormat::YENC) {
        if (disc->capacity() > std::numeric_limits<int>::max()) {
            ModuleInfo info;
            info.filePath = sourceName;
            info.format = ModuleFormat::YENC;
            info.description = QStringLiteral("yEnc encoded data");
            info.error = QStringLiteral("yEnc input is too large to materialise");
            return peare::makeUnique<DetectedModule>(std::move(info));
        }
        const std::vector<std::uint8_t> all = disc->readAll();
        return YencModule::open(
            QByteArray(reinterpret_cast<const char*>(all.data()), int(all.size())), sourceName);
    }
    if (detected.format == ModuleFormat::INTEL_HEX)
        return IhexModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::MOTOROLA_SREC)
        return SrecModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::SBL1)
        return Sbl1Module::open(disc, sourceName);
    if (detected.format == ModuleFormat::ELF_FIRMWARE)
        return ElfFirmwareModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::UEFI_FIRMWARE_VOLUME)
        return UefiFirmwareVolumeModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::TI_TXT)
        return TiTxtModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::TEKTRONIX_HEX)
        return TekHexModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::ASCII85)
        return Ascii85Module::open(disc, sourceName);
    if (detected.format == ModuleFormat::BTOA)
        return BtoaModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::ASCIIHEX)
        return AsciiHexModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::Z85)
        return Z85Module::open(disc, sourceName);
    if (detected.format == ModuleFormat::LHA) {
        return LhaModule::open(disc, sourceName);
    }
    if (detected.format == ModuleFormat::WPI)
        return WpiModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::ASAR) return AsarModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::VEEAM_VBK) return VbkModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::PS3_PUP) return Ps3PupModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::WAD) return WadModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::ZPAQ) {
        return ZpaqModule::open(disc, sourceName, password);
    }
    if (detected.format == ModuleFormat::Unknown &&
        QFileInfo(sourceName).suffix().compare(QStringLiteral("zpaq"), Qt::CaseInsensitive) == 0) {
        return ZpaqModule::open(disc, sourceName, password);
    }
    if (detected.format == ModuleFormat::QUAKE_PAK)
        return QuakePakModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::BLAKHOLE)
        return BlakHoleModule::open(disc, sourceName, password);
    if (detected.format == ModuleFormat::NARC) return NarcModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::MTF) return MtfModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::PARALLELS_HDD) return ParallelsModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::PS2_ROMDIR) return Ps2RomdirModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::MSG ||
        (MsiModule::hasCompoundMagic(header.left(8)) && MsgModule::isOutlookMessage(disc)))
        return MsgModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::MSI ||
        (detected.format == ModuleFormat::Unknown && MsiModule::hasInstallerExtension(sourceName) &&
         MsiModule::hasCompoundMagic(header.left(8))))
        return MsiModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::RAW_DISK) return RawDiskModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::FLOPPY_IMAGE)
        return FloppyImageModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::VHD) return VhdModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::VDI) return VdiModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::QCOW || detected.format == ModuleFormat::QCOW2)
        return QcowModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::QED) return QedModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::COW) return CowModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::BOCHS) return BochsModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::CLOOP) return CloopModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::VHDX) return VhdxModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::SDI) return SdiModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::XVA) return XvaModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::SWAP) return SwapModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::LVM) return LvmModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::LINUX_RAID) return LinuxRaidModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::DYNAMIC_DISK) return DynamicDiskModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::EXT) return ExtModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::NTFS) return NtfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::XFS) return XfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::JFS) return JfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::JFS2) return Jfs2Module::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::HPFS) return HpfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::SQUASHFS) return SquashFsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::CRAMFS) return CramFsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::HFSPLUS) return HfsPlusModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::DMG) return DmgModule::open(disc, sourceName);
    if (detected.format == ModuleFormat::BTRFS) return BtrfsModule::open(disc, sourceName, subPath);
    if (detected.format == ModuleFormat::REGISTRY) {
        ModulePtr bcd = BootConfigModule::open(disc, sourceName, subPath);
        if (bcd->info().isValid()) return bcd;
        return RegistryModule::open(disc, sourceName, subPath);
    }
    if (!allowBufferFallback) {
        ModuleInfo info;
        info.filePath = sourceName;
        info.format = detected.format;
        info.description = detected.description;
        info.error = detected.format == ModuleFormat::Unknown
            ? detected.error
            : QStringLiteral("No in-memory parser is available for this format");
        return peare::makeUnique<DetectedModule>(std::move(info));
    }
    if (disc->capacity() > std::numeric_limits<int>::max()) {
        ModuleInfo info;
        info.filePath = sourceName;
        info.format = detected.format;
        info.description = detected.description;
        info.error = QStringLiteral("Embedded payload exceeds the in-memory parser limit");
        return peare::makeUnique<DetectedModule>(std::move(info));
    }

    // Non-filesystem formats need the whole content: materialise once in memory.
    const std::vector<std::uint8_t> all = disc->readAll();
    return open(QByteArray(reinterpret_cast<const char*>(all.data()),
                           static_cast<int>(all.size())), sourceName, password, tibxPrivateKey, tibxKeyPassphrase);
}

ModulePtr ModuleFactory::open(const QByteArray& data, const QString& logicalName,
                              const QString& password, const QByteArray& tibxPrivateKey, const QString& tibxKeyPassphrase)
{
    if (hasAdzExtension(logicalName) && data.size() >= 2 &&
        static_cast<unsigned char>(data[0]) == 0x1F &&
        static_cast<unsigned char>(data[1]) == 0x8B) {
        const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        return AdzModule::open(source, logicalName);
    }
    if (data.size() >= 901120 && data.size() % 512 == 0 && data.startsWith("DOS") &&
        (static_cast<unsigned char>(data[3]) & 0xF8) == 0) {
        const fs::ByteStorePtr image = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        return FloppyImageModule::open(image, logicalName);
    }
    if (RpmModule::hasSupportedExtension(logicalName)) return RpmModule::open(data, logicalName);
    if (DebModule::hasSupportedExtension(logicalName)) return DebModule::open(data, logicalName);
    // A Siemens common-file IMG may start with B000FF; its footer is the outer
    // format discriminator and therefore takes precedence. QByteArray access is
    // O(1), so this adds no scan or extra materialisation.
    if (data.size() >= 64) {
        const auto* p = reinterpret_cast<const unsigned char*>(
            data.constData() + data.size() - 4);
        const quint32 magic = quint32(p[0]) | (quint32(p[1]) << 8) |
                              (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
        if (magic == 0x03031998U)
            return SiemensImgModule::open(data, logicalName);
    }
    const fs::ByteStorePtr pakProbe = std::make_shared<fs::MemoryStore>(
        reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
    if (F2fsModule::hasPrefix(data)) return F2fsModule::open(pakProbe, logicalName);
    if (Dc42Module::hasPrefix(data)) return Dc42Module::open(pakProbe, logicalName);
    if (DartModule::hasPrefix(data)) return DartModule::open(pakProbe, logicalName);
    if (TwoImgModule::hasPrefix(data)) return TwoImgModule::open(pakProbe, logicalName);
    if (LittleFsModule::hasHeader(data.left(307)) || LittleFsModule::hasAlternateHeader(pakProbe))
        return LittleFsModule::open(pakProbe, logicalName);
    if (Jffs2Module::hasHeader(pakProbe)) return Jffs2Module::open(pakProbe, logicalName);
    if (JffsModule::hasHeader(pakProbe)) return JffsModule::open(pakProbe, logicalName);
    if (SpiffsModule::hasHeader(pakProbe)) return SpiffsModule::open(pakProbe, logicalName);
    if (UnrealPakModule::hasFooter(*pakProbe))
        return UnrealPakModule::open(pakProbe, logicalName, password);

    if (FloppyImageModule::hasSupportedExtension(logicalName) &&
        fs::floppyGeometryForCapacity(data.size()).valid()) {
        const ModuleFormatInfo strong = ModuleFormatDetector::detectNestedBuffer(data.left(0x14000));
        if (strong.format == ModuleFormat::Unknown || strong.format == ModuleFormat::FAT) {
            const fs::ByteStorePtr image = std::make_shared<fs::MemoryStore>(
                reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
            return FloppyImageModule::open(image, logicalName);
        }
    }

    const QByteArray rarProbe = data.left(qMin<qsizetype>(data.size(), 1024 * 1024 + 7));
    const ModuleFormat rarProbeFormat =
        ModuleFormatDetector::detectNestedBuffer(rarProbe).format;
    if (rarProbeFormat == ModuleFormat::RAR4 || rarProbeFormat == ModuleFormat::RAR5) {
        const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        return rarProbeFormat == ModuleFormat::RAR4
            ? Rar4Module::open(source, logicalName, password)
            : Rar5Module::open(source, logicalName, password);
    }

    // Strong signatures can be dispatched directly from memory. This is the
    // common path for an archive stored in a PE resource and avoids a temporary
    // file plus a second complete read.
    const QString suffix = QFileInfo(logicalName).suffix();
    if ((suffix.compare(QStringLiteral("xxe"), Qt::CaseInsensitive) == 0 ||
         suffix.compare(QStringLiteral("xx"), Qt::CaseInsensitive) == 0) &&
        XxencodeModule::hasHeader(data, false))
        return XxencodeModule::open(data, logicalName);

    const ModuleFormatInfo direct = ModuleFormatDetector::detectNestedBuffer(data.left(0x14000));
    if (direct.format == ModuleFormat::QNX6)
        return Qnx6Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())), logicalName);
    if (direct.format == ModuleFormat::Unknown || direct.format == ModuleFormat::DosMZ ||
        Z85Module::hasExtension(logicalName)) {
        const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        ModulePtr encoded = openTextEncodingIfValid(source, logicalName);
        if (encoded) return encoded;
    }
    if (direct.format == ModuleFormat::Unknown && Base64Module::hasExtension(logicalName))
        return Base64Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::Unknown && Base32Module::hasExtension(logicalName))
        return Base32Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::XNB)
        return XnbModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::DXBC)
        return DxbcModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::NUP)
        return NupModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::XDBF)
        return XdbfModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::RPM) return RpmModule::open(data, logicalName);
    if (direct.format == ModuleFormat::Unknown && TarModule::hasEmptyArchiveName(logicalName)) {
        const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        ModulePtr empty = TarModule::openEmpty(source, logicalName);
        if (empty) return empty;
    }
    if (direct.format == ModuleFormat::CHM) return ChmModule::open(data, logicalName);
    if (direct.format == ModuleFormat::Unknown && LzmaModule::hasExtension(logicalName))
        return LzmaModule::open(data, logicalName);
    if (direct.format == ModuleFormat::Unknown &&
        BrotliModule::hasSupportedExtension(logicalName))
        return BrotliModule::open(data, logicalName);
    if (direct.format == ModuleFormat::WINCE_ROM)
        return WinceRomModule::open(data, logicalName);
    if (direct.format == ModuleFormat::WPI)
        return WpiModule::open(data, logicalName);
    if (direct.format == ModuleFormat::RAR4) {
        const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        return Rar4Module::open(source, logicalName, password);
    }
    if (direct.format == ModuleFormat::RAR5) {
        const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        return Rar5Module::open(source, logicalName, password);
    }
    const ModuleFormatInfo nestedArj = ModuleFormatDetector::detectNestedBuffer(
        data.left(qMin<qsizetype>(data.size(), 16 * 1024 * 1024)));
    if (nestedArj.format == ModuleFormat::ARJ && nestedArj.headerOffset > 0) {
        const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        return ArjModule::open(source, logicalName, password, nestedArj.headerOffset);
    }
    if (direct.format == ModuleFormat::UNREAL_PAK) {
        const fs::ByteStorePtr source = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        return UnrealPakModule::open(source, logicalName, password);
    }
    if (direct.format == ModuleFormat::QUAKE_PAK)
        return QuakePakModule::open(data, logicalName);
    if (direct.format == ModuleFormat::BLAKHOLE)
        return BlakHoleModule::open(data, logicalName, password);
    if (direct.format == ModuleFormat::ZPAQ)
        return ZpaqModule::open(data, logicalName, password);
    if (direct.format == ModuleFormat::Unknown &&
        QFileInfo(logicalName).suffix().compare(QStringLiteral("zpaq"), Qt::CaseInsensitive) == 0)
        return ZpaqModule::open(data, logicalName, password);
    if (direct.format == ModuleFormat::NARC) return NarcModule::open(data, logicalName);
    if (direct.format == ModuleFormat::FFU)
        return FfuModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::UFS)
        return UfsModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::XAP && PlayReadyXapModule::isHeader(data.left(0x20)))
        return PlayReadyXapModule::open(data, logicalName);
    if (isEncryptedAppFamily(direct.format)) return EAppxModule::open(data, logicalName);
    if (QFileInfo(logicalName).suffix().compare(QStringLiteral("imz"), Qt::CaseInsensitive) == 0 &&
        isZipFamily(direct.format))
        return ImzModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (isZipFamily(direct.format))
        return ZipModule::open(data, logicalName);
    if (direct.format == ModuleFormat::CAB)
        return CabModule::open(data, logicalName);
    if (direct.format == ModuleFormat::TAR)
        return TarModule::open(data, logicalName);
    if (direct.format == ModuleFormat::CPIO)
        return CpioModule::open(data, logicalName);
    if (direct.format == ModuleFormat::UNIX_COMPRESS)
        return UnixCompressModule::open(data, logicalName);
    if (direct.format == ModuleFormat::LZIP)
        return LzipModule::open(data, logicalName);
    if (direct.format == ModuleFormat::LZMA)
        return LzmaModule::open(data, logicalName);
    if (direct.format == ModuleFormat::ZSTD)
        return ZstdModule::open(data, logicalName);
    if (direct.format == ModuleFormat::LZ4)
        return Lz4FrameModule::open(data, logicalName);
    if (direct.format == ModuleFormat::XZ)
        return XzModule::open(data, logicalName);
    if (direct.format == ModuleFormat::UUE)
        return UuencodeModule::open(data, logicalName);
    if (direct.format == ModuleFormat::XXE)
        return XxencodeModule::open(data, logicalName);
    if (direct.format == ModuleFormat::YENC)
        return YencModule::open(data, logicalName);
    if (direct.format == ModuleFormat::INTEL_HEX)
        return IhexModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::MOTOROLA_SREC)
        return SrecModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::SBL1)
        return Sbl1Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::ELF_FIRMWARE)
        return ElfFirmwareModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::UEFI_FIRMWARE_VOLUME)
        return UefiFirmwareVolumeModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::TI_TXT)
        return TiTxtModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::TEKTRONIX_HEX)
        return TekHexModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::ASCII85)
        return Ascii85Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::BTOA)
        return BtoaModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::ASCIIHEX)
        return AsciiHexModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::BASE64)
        return Base64Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::BASE32)
        return Base32Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::BASE16)
        return Base16Module::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::QUOTED_PRINTABLE)
        return QuotedPrintableModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::LHA)
        return LhaModule::open(data, logicalName);
    if (direct.format == ModuleFormat::PEA)
        return PeaModule::open(data, logicalName, password);
    if (direct.format == ModuleFormat::SEVEN_ZIP)
        return SevenZipModule::open(data, logicalName, password);
    if (direct.format == ModuleFormat::Unknown && LhaModule::hasHeader(data))
        return LhaModule::open(data, logicalName);
    if (direct.format == ModuleFormat::ASAR)
        return AsarModule::open(data, logicalName);
    if (direct.format == ModuleFormat::XAR)
        return XarModule::open(data, logicalName);
    if (direct.format == ModuleFormat::SIMS3PACK)
        return Sims3PackModule::open(data, logicalName);
    if (direct.format == ModuleFormat::SYMBIAN_SIS)
        return SymbianSisModule::open(data, logicalName);
    if (direct.format == ModuleFormat::VEEAM_VBK)
        return VbkModule::open(std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size())),
            logicalName);
    if (direct.format == ModuleFormat::PS3_PUP)
        return Ps3PupModule::open(data, logicalName);
    if (direct.format == ModuleFormat::PS2_ROMDIR)
        return Ps2RomdirModule::open(data, logicalName);
    if (direct.format == ModuleFormat::MSG)
        return MsgModule::open(data, logicalName);
    if (direct.format == ModuleFormat::MAC_RESOURCE_FORK)
        return ResourceForkModule::open(data, logicalName);
    if (direct.format == ModuleFormat::APPLE_SINGLE)
        return AppleForkModule::open(data, logicalName);
    if (direct.format == ModuleFormat::APPLE_DOUBLE)
        return AppleForkModule::open(data, logicalName);
    if (direct.format == ModuleFormat::MAC_BINARY)
        return MacBinaryModule::open(data, logicalName);
    if (direct.format == ModuleFormat::BINHEX)
        return BinHexModule::open(data, logicalName);
    if (direct.format == ModuleFormat::Unknown && MsiModule::hasCompoundMagic(data.left(8))) {
        const fs::ByteStorePtr compoundStore = std::make_shared<fs::MemoryStore>(
            reinterpret_cast<const std::uint8_t*>(data.constData()), std::size_t(data.size()));
        if (MsgModule::isOutlookMessage(compoundStore))
            return MsgModule::open(compoundStore, logicalName);
    }
    if (direct.format == ModuleFormat::MSI ||
        (direct.format == ModuleFormat::Unknown && MsiModule::hasInstallerExtension(logicalName) &&
         MsiModule::hasCompoundMagic(data.left(8))))
        return MsiModule::open(data, logicalName);
    if (direct.format == ModuleFormat::SZDD)
        return SzddModule::open(data, logicalName);
    if (direct.format == ModuleFormat::KWAJ)
        return KwajModule::open(data, logicalName);
    if (direct.format == ModuleFormat::XBCOMPRESS)
        return XbcompressModule::open(data, logicalName);
    if (direct.format == ModuleFormat::NSIS)
        return NsisModule::open(data, logicalName);
    if (direct.format == ModuleFormat::XUIZ)
        return XuizModule::open(data, logicalName);
    if (direct.format == ModuleFormat::SIEMENS_FWF)
        return SiemensFwfModule::open(data, logicalName);
    if (direct.format == ModuleFormat::SIEMENS_ADONIS)
        return SiemensAdonisModule::open(data, logicalName);
    if (direct.format == ModuleFormat::SIEMENS_FSF)
        return SiemensFsfModule::open(data, logicalName);
    if (direct.format == ModuleFormat::OS2_EA)
        return Os2EaModule::open(data, logicalName);
    if (direct.format == ModuleFormat::RESX)
        return ResxModule::open(data, logicalName);
    if (direct.format == ModuleFormat::DOTNET_RESOURCES)
        return DotNetResourcesModule::open(data, logicalName);
    if (direct.format == ModuleFormat::ACE)
        return AceModule::open(data, logicalName, password);
    if (direct.format == ModuleFormat::ALZ)
        return AlzModule::open(data, logicalName, password);
    if (direct.format == ModuleFormat::EGG)
        return EggModule::open(data, logicalName, password);
    if (direct.format == ModuleFormat::AMIGA_DMS)
        return DmsModule::open(data, logicalName, password);

    ModuleFormatInfo detected = ModuleFormatDetector::detectBuffer(data);
    if (detected.format == ModuleFormat::Unknown && CpmModule::hasImage(data))
        detected.format = ModuleFormat::CPM;
    if (detected.format == ModuleFormat::PE) {
        ModulePtr sfx = SevenZipModule::openSfx(data, logicalName, password);
        if (sfx) return sfx;
        std::unique_ptr<UpxModule> upx = UpxModule::open(data, logicalName);
        if (upx) return ModulePtr(upx.release());
    }
    if (detected.format == ModuleFormat::Unknown &&
        BrotliModule::hasSupportedExtension(logicalName))
        return BrotliModule::open(data, logicalName);
    if (detected.format == ModuleFormat::PE) {
        ModulePtr fileModule = PeFileModule::open(data, logicalName);
        if (fileModule->info().isValid()) return fileModule;
        ModulePtr imageModule = PeImageModule::open(data, logicalName);
        if (imageModule->info().isValid()) return imageModule;
        return fileModule;
    }
    if (detected.format == ModuleFormat::NE) return NeModule::open(data, logicalName);
    if (detected.format == ModuleFormat::LE) return LeModule::open(data, logicalName);
    if (detected.format == ModuleFormat::LX) return LxModule::open(data, logicalName);
    if (detected.format == ModuleFormat::XEX) return XexModule::open(data, logicalName);
    if (detected.format == ModuleFormat::XBE) return XbeModule::open(data, logicalName);
    if (detected.format == ModuleFormat::LIVE_PIRS)
        return LivePirsModule::open(data, logicalName);
    if (detected.format == ModuleFormat::CON)
        return ConModule::open(data, logicalName);
    if (detected.format == ModuleFormat::OS2_PACK)
        return Os2PackModule::open(data, logicalName);
    if (detected.format == ModuleFormat::WAD)
        return WadModule::open(data, logicalName);
    if (detected.format == ModuleFormat::QUAKE_PAK)
        return QuakePakModule::open(data, logicalName);
    if (detected.format == ModuleFormat::BLAKHOLE)
        return BlakHoleModule::open(data, logicalName, password);
    if (detected.format == ModuleFormat::NARC) return NarcModule::open(data, logicalName);
    if (detected.format == ModuleFormat::MTF)
        return MtfModule::open(data, logicalName);
    if (detected.format == ModuleFormat::CUE_BIN ||
        detected.format == ModuleFormat::MDF_MDS || detected.format == ModuleFormat::DosMZ) {
        ModuleInfo info;
        info.filePath = logicalName;
        info.format = detected.format;
        info.description = detected.description;
        info.headerOffset = detected.headerOffset;
        info.error = QStringLiteral("This embedded format has no in-memory parser");
        return peare::makeUnique<DetectedModule>(std::move(info));
    }
    if (detected.format == ModuleFormat::Unknown) {
        ModuleInfo info;
        info.filePath = logicalName;
        info.error = detected.error.isEmpty()
            ? QStringLiteral("Unknown embedded file format") : detected.error;
        return peare::makeUnique<DetectedModule>(std::move(info));
    }

    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(data.size()));
    if (!bytes.empty())
        std::copy(reinterpret_cast<const std::uint8_t*>(data.constData()),
                  reinterpret_cast<const std::uint8_t*>(data.constData()) + data.size(),
                  bytes.begin());
    fs::ByteStorePtr store = std::make_shared<fs::MemoryStore>(std::move(bytes));
    return openStore(store, logicalName, QString(), password, tibxPrivateKey,
                     tibxKeyPassphrase, false);
}

} // namespace peare

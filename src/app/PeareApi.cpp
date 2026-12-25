#include "PeareApi.h"
#include "peare/peare_decoder.h"

#include <QDir>
#include <QFileInfo>
#include <QtEndian>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <utility>

namespace pearegui {
namespace {

std::atomic<quint64> fullPayloadRequests{0};

peare_status setTibxKeyPassphrase(peare_opener_handle handle, const QString& passphrase) {
    if (passphrase.contains(QChar(0))) return PEARE_STATUS_INVALID_ARGUMENT;
    QByteArray utf8 = passphrase.toUtf8();
    const peare_status status = peare_opener_set_tibx_key_passphrase(
        handle, passphrase.isNull() ? nullptr : utf8.constData());
    utf8.fill(0);
    return status;
}

struct ResourceResolverContext {
    const Session* session = nullptr;
    std::map<QString, QByteArray> payloads;

    explicit ResourceResolverContext(const Session* source) : session(source) {}
};

peare_status resolveResource(void* userData, const char* typeUtf8, size_t typeLength,
                             const char* nameUtf8, size_t nameLength,
                             const uint8_t** outPayload, size_t* outLength)
{
    if (!userData || !typeUtf8 || !nameUtf8 || !outPayload || !outLength)
        return PEARE_STATUS_INVALID_ARGUMENT;
    auto* context = static_cast<ResourceResolverContext*>(userData);
    const QString type = QString::fromUtf8(typeUtf8, int(typeLength));
    const QString name = QString::fromUtf8(nameUtf8, int(nameLength));
    Resource resource = context->session->findResource(type, name);
    if (!resource.isValid()) return PEARE_STATUS_NOT_FOUND;
    auto inserted = context->payloads.emplace(type.toUpper() + QChar(0x1f) + name.toUpper(), resource.payload());
    *outPayload = reinterpret_cast<const uint8_t*>(inserted.first->second.constData());
    *outLength = size_t(inserted.first->second.size());
    return PEARE_STATUS_OK;
}

} // namespace

quint64 fullPayloadRequestCount()
{
    return fullPayloadRequests.load(std::memory_order_relaxed);
}

QString blobToString(const peare_blob& blob)
{
    return QString::fromUtf8(reinterpret_cast<const char*>(blob.bytes), static_cast<int>(blob.length));
}

QString statusText(peare_status status)
{
    return QString::fromUtf8(peare_status_message(status));
}

QString containerName(peare_container_format format)
{
    switch (format) {
    case PEARE_CONTAINER_DOS_MZ: return QStringLiteral("DOS MZ");
    case PEARE_CONTAINER_PE: return QStringLiteral("PE");
    case PEARE_CONTAINER_NE: return QStringLiteral("NE");
    case PEARE_CONTAINER_LE: return QStringLiteral("LE");
    case PEARE_CONTAINER_LX: return QStringLiteral("LX");
    case PEARE_CONTAINER_XEX: return QStringLiteral("XEX");
    case PEARE_CONTAINER_XBE: return QStringLiteral("XBE");
    case PEARE_CONTAINER_XUIZ: return QStringLiteral("XUIZ");
    case PEARE_CONTAINER_LIVE_PIRS: return QStringLiteral("LIVE/PIRS");
    case PEARE_CONTAINER_CON: return QStringLiteral("CON");
    case PEARE_CONTAINER_OS2_PACK: return QStringLiteral("OS/2 PACK");
    case PEARE_CONTAINER_OS2_EA: return QStringLiteral("OS/2 EA");
    case PEARE_CONTAINER_RESX: return QStringLiteral("RESX");
    case PEARE_CONTAINER_CUE_BIN: return QStringLiteral("BIN/CUE");
    case PEARE_CONTAINER_SZDD: return QStringLiteral("SZDD");
    case PEARE_CONTAINER_SIEMENS_IMG: return QStringLiteral("Siemens IMG");
    case PEARE_CONTAINER_SIEMENS_ADONIS: return QStringLiteral("Siemens ADONIS");
    case PEARE_CONTAINER_SIEMENS_FWF: return QStringLiteral("Siemens FWF");
    case PEARE_CONTAINER_SIEMENS_FSF: return QStringLiteral("Siemens FSF");
    case PEARE_CONTAINER_ISO9660: return QStringLiteral("ISO 9660");
    case PEARE_CONTAINER_WIM: return QStringLiteral("WIM");
    case PEARE_CONTAINER_TIBX: return QStringLiteral("TIBX");
    case PEARE_CONTAINER_TIB: return QStringLiteral("TIB");
    case PEARE_CONTAINER_UNREAL_PAK: return QStringLiteral("Unreal PAK");
    case PEARE_CONTAINER_FAT: return QStringLiteral("FAT");
    case PEARE_CONTAINER_LITTLEFS: return QStringLiteral("LittleFS");
    case PEARE_CONTAINER_SPIFFS: return QStringLiteral("SPIFFS");
    case PEARE_CONTAINER_JFFS2: return QStringLiteral("JFFS2");
    case PEARE_CONTAINER_EROFS: return QStringLiteral("EROFS");
    case PEARE_CONTAINER_F2FS: return QStringLiteral("F2FS");
    case PEARE_CONTAINER_DC42: return QStringLiteral("DC42");
    case PEARE_CONTAINER_DART: return QStringLiteral("DART");
    case PEARE_CONTAINER_TWOIMG: return QStringLiteral("2IMG");
    case PEARE_CONTAINER_MINIX: return QStringLiteral("MINIX");
    case PEARE_CONTAINER_ROMFS: return QStringLiteral("ROMFS");
    case PEARE_CONTAINER_SYSV_BFS: return QStringLiteral("System V BFS");
    case PEARE_CONTAINER_BEFS: return QStringLiteral("BeFS");
    case PEARE_CONTAINER_REFS: return QStringLiteral("ReFS");
    case PEARE_CONTAINER_QNX4: return QStringLiteral("QNX 4");
    case PEARE_CONTAINER_QNX6: return QStringLiteral("QNX 6");
    case PEARE_CONTAINER_BTOA: return QStringLiteral("btoa");
    case PEARE_CONTAINER_Z85: return QStringLiteral("Z85");
    case PEARE_CONTAINER_QED: return QStringLiteral("QED");
    case PEARE_CONTAINER_COW: return QStringLiteral("COW");
    case PEARE_CONTAINER_CSO: return QStringLiteral("CSO");
    case PEARE_CONTAINER_ZSO: return QStringLiteral("ZSO");
    case PEARE_CONTAINER_DAX: return QStringLiteral("DAX");
    case PEARE_CONTAINER_AMIGA_DMS: return QStringLiteral("Amiga DMS");
    case PEARE_CONTAINER_BOCHS: return QStringLiteral("BOCHS");
    case PEARE_CONTAINER_CLOOP: return QStringLiteral("CLOOP");
    case PEARE_CONTAINER_SPARSEBUNDLE: return QStringLiteral("Sparsebundle");
    case PEARE_CONTAINER_PRODOS: return QStringLiteral("ProDOS");
    case PEARE_CONTAINER_PASCAL: return QStringLiteral("Apple Pascal");
    case PEARE_CONTAINER_CPM: return QStringLiteral("CP/M");
    case PEARE_CONTAINER_HFS: return QStringLiteral("HFS");
    case PEARE_CONTAINER_MFS: return QStringLiteral("MFS");
    case PEARE_CONTAINER_AMIGA_VOLUME: return QStringLiteral("Amiga DOS volume");
    case PEARE_CONTAINER_APPLE_DOS: return QStringLiteral("Apple DOS");
    case PEARE_CONTAINER_ACORN_DFS: return QStringLiteral("Acorn DFS");
    case PEARE_CONTAINER_WATFORD_DFS: return QStringLiteral("Watford DFS");
    case PEARE_CONTAINER_ADFS: return QStringLiteral("Acorn ADFS");
    case PEARE_CONTAINER_JFFS: return QStringLiteral("JFFS");
    case PEARE_CONTAINER_UDF: return QStringLiteral("UDF");
    case PEARE_CONTAINER_UFS: return QStringLiteral("UFS");
    case PEARE_CONTAINER_EXFAT: return QStringLiteral("exFAT");
    case PEARE_CONTAINER_VMDK: return QStringLiteral("VMDK");
    case PEARE_CONTAINER_VHD: return QStringLiteral("VHD");
    case PEARE_CONTAINER_VDI: return QStringLiteral("VDI");
    case PEARE_CONTAINER_QCOW: return QStringLiteral("QCOW");
    case PEARE_CONTAINER_QCOW2: return QStringLiteral("QCOW2");
    case PEARE_CONTAINER_FLOPPY_IMAGE: return QStringLiteral("Floppy image");
    case PEARE_CONTAINER_PS3_PUP: return QStringLiteral("PS3 PUP");
    case PEARE_CONTAINER_WAD: return QStringLiteral("WAD");
    case PEARE_CONTAINER_MTF: return QStringLiteral("MTF / BKF");
    case PEARE_CONTAINER_MDF_MDS: return QStringLiteral("MDF / MDS");
    case PEARE_CONTAINER_PARALLELS_HDD: return QStringLiteral("Parallels HDD");
    case PEARE_CONTAINER_PS2_ROMDIR: return QStringLiteral("PS2 ROMDIR");
    case PEARE_CONTAINER_MSI: return QStringLiteral("MSI");
    case PEARE_CONTAINER_MSG: return QStringLiteral("Outlook MSG");
    case PEARE_CONTAINER_APPX: return QStringLiteral("APPX");
    case PEARE_CONTAINER_MSIX: return QStringLiteral("MSIX");
    case PEARE_CONTAINER_APPXBUNDLE: return QStringLiteral("APPXBUNDLE");
    case PEARE_CONTAINER_EAPPX: return QStringLiteral("EAPPX");
    case PEARE_CONTAINER_EMSIX: return QStringLiteral("EMSIX");
    case PEARE_CONTAINER_EAPPXBUNDLE: return QStringLiteral("EAPPXBUNDLE");
    case PEARE_CONTAINER_EMSIXBUNDLE: return QStringLiteral("EMSIXBUNDLE");
    case PEARE_CONTAINER_XAP: return QStringLiteral("XAP");
    case PEARE_CONTAINER_VHDX: return QStringLiteral("VHDX");
    case PEARE_CONTAINER_SDI: return QStringLiteral("SDI");
    case PEARE_CONTAINER_XVA: return QStringLiteral("XVA");
    case PEARE_CONTAINER_SWAP: return QStringLiteral("Swap");
    case PEARE_CONTAINER_LVM: return QStringLiteral("LVM");
    case PEARE_CONTAINER_EXT: return QStringLiteral("ext");
    case PEARE_CONTAINER_NTFS: return QStringLiteral("NTFS");
    case PEARE_CONTAINER_XFS: return QStringLiteral("XFS");
    case PEARE_CONTAINER_JFS: return QStringLiteral("JFS");
    case PEARE_CONTAINER_HPFS: return QStringLiteral("HPFS");
    case PEARE_CONTAINER_FFU: return QStringLiteral("FFU");
    case PEARE_CONTAINER_SQUASHFS: return QStringLiteral("SquashFS");
    case PEARE_CONTAINER_CRAMFS: return QStringLiteral("CramFS");
    case PEARE_CONTAINER_HFSPLUS: return QStringLiteral("HFS+");
    case PEARE_CONTAINER_DMG: return QStringLiteral("DMG");
    case PEARE_CONTAINER_BTRFS: return QStringLiteral("Btrfs");
    case PEARE_CONTAINER_REGISTRY: return QStringLiteral("Registry");
    case PEARE_CONTAINER_BOOTCONFIG: return QStringLiteral("BCD");
    case PEARE_CONTAINER_CAB: return QStringLiteral("CAB");
    case PEARE_CONTAINER_RAW_DISK: return QStringLiteral("RAW");
    case PEARE_CONTAINER_ZIP: return QStringLiteral("ZIP");
    case PEARE_CONTAINER_TAR: return QStringLiteral("TAR");
    case PEARE_CONTAINER_ASAR: return QStringLiteral("ASAR");
    case PEARE_CONTAINER_LINUX_RAID: return QStringLiteral("Linux RAID");
    case PEARE_CONTAINER_DYNAMIC_DISK: return QStringLiteral("Dynamic Disk");
    case PEARE_CONTAINER_WINCE_ROM: return QStringLiteral("Windows CE ROM / IMGFS");
    case PEARE_CONTAINER_RESOURCE_FORK: return QStringLiteral("Apple resource fork");
    case PEARE_CONTAINER_APPLE_SINGLE: return QStringLiteral("AppleSingle");
    case PEARE_CONTAINER_APPLE_DOUBLE: return QStringLiteral("AppleDouble");
    case PEARE_CONTAINER_MAC_BINARY: return QStringLiteral("MacBinary");
    case PEARE_CONTAINER_BINHEX: return QStringLiteral("BinHex 4.0");
    case PEARE_CONTAINER_PEA: return QStringLiteral("PEA");
    case PEARE_CONTAINER_BLAKHOLE: return QStringLiteral("BlakHole");
    case PEARE_CONTAINER_UPX: return QStringLiteral("UPX");
    case PEARE_CONTAINER_SBL1: return QStringLiteral("Qualcomm SBL1");
    case PEARE_CONTAINER_ELF_FIRMWARE: return QStringLiteral("ELF firmware");
    case PEARE_CONTAINER_UEFI_FIRMWARE_VOLUME: return QStringLiteral("UEFI firmware volume");
    case PEARE_CONTAINER_QUAKE_PAK: return QStringLiteral("Quake PAK");
    case PEARE_CONTAINER_NARC: return QStringLiteral("NARC");
    case PEARE_CONTAINER_XXE: return QStringLiteral("XXencode");
    case PEARE_CONTAINER_YENC: return QStringLiteral("yEnc");
    case PEARE_CONTAINER_MOTOROLA_SREC: return QStringLiteral("Motorola S-Record");
    case PEARE_CONTAINER_TI_TXT: return QStringLiteral("TI-TXT");
    case PEARE_CONTAINER_WPI: return QStringLiteral("OS/2 WarpIN");
    case PEARE_CONTAINER_BZIP2: return QStringLiteral("BZIP2");
    case PEARE_CONTAINER_AR: return QStringLiteral("ar");
    case PEARE_CONTAINER_CPIO: return QStringLiteral("cpio");
    case PEARE_CONTAINER_UNIX_COMPRESS: return QStringLiteral("compress (.Z)");
      case PEARE_CONTAINER_LZIP: return QStringLiteral("Lzip");
    case PEARE_CONTAINER_ZSTD: return QStringLiteral("Zstandard");
    case PEARE_CONTAINER_BROTLI: return QStringLiteral("Brotli");
    case PEARE_CONTAINER_LZ4: return QStringLiteral("LZ4");
    case PEARE_CONTAINER_ARJ: return QStringLiteral("ARJ");
    case PEARE_CONTAINER_ACE: return QStringLiteral("ACE");
    case PEARE_CONTAINER_ALZ: return QStringLiteral("ALZ");
    case PEARE_CONTAINER_EGG: return QStringLiteral("EGG");
    case PEARE_CONTAINER_ISZ: return QStringLiteral("ISZ");
    case PEARE_CONTAINER_XAR: return QStringLiteral("XAR");
    case PEARE_CONTAINER_SIM3PACK: return QStringLiteral("The Sims 3 package");
    case PEARE_CONTAINER_SYMBIAN_SIS: return QStringLiteral("Symbian SIS/SISX");
    case PEARE_CONTAINER_VEEAM_VBK: return QStringLiteral("Veeam VBK");
    case PEARE_CONTAINER_LZMA: return QStringLiteral("LZMA");
    case PEARE_CONTAINER_UUE: return QStringLiteral("UUencode");
    case PEARE_CONTAINER_LHA: return QStringLiteral("LHA / LZH");
    case PEARE_CONTAINER_RAR4: return QStringLiteral("RAR4");
    case PEARE_CONTAINER_RAR5: return QStringLiteral("RAR5");
    case PEARE_CONTAINER_SEVEN_ZIP: return QStringLiteral("7-Zip");
    case PEARE_CONTAINER_GZIP: return QStringLiteral("GZIP");
    case PEARE_CONTAINER_XZ: return QStringLiteral("XZ");
    case PEARE_CONTAINER_INTEL_HEX: return QStringLiteral("Intel HEX");
    case PEARE_CONTAINER_DEB: return QStringLiteral("Debian package");
    case PEARE_CONTAINER_RPM: return QStringLiteral("RPM package");
    case PEARE_CONTAINER_CHM: return QStringLiteral("CHM");
    case PEARE_CONTAINER_KWAJ: return QStringLiteral("KWAJ");
    case PEARE_CONTAINER_XBCOMPRESS: return QStringLiteral("XBCOMPRESS");
    case PEARE_CONTAINER_NSIS: return QStringLiteral("NSIS");
    case PEARE_CONTAINER_ANDROID_SPARSE: return QStringLiteral("Android sparse image");
    case PEARE_CONTAINER_ANDROID_SUPER: return QStringLiteral("Android super image");
    case PEARE_CONTAINER_XNB: return QStringLiteral("XNB");
    case PEARE_CONTAINER_DXBC: return QStringLiteral("DXBC");
    case PEARE_CONTAINER_NUP: return QStringLiteral("NUP");
    case PEARE_CONTAINER_XDBF: return QStringLiteral("XDBF");
    case PEARE_CONTAINER_ANDROID_APK: return QStringLiteral("Android APK");
    default: return QStringLiteral("Unknown");
    }
}

QByteArray platformContextUtf8(peare_platform platform)
{
    switch (platform) {
    case PEARE_PLATFORM_WINDOWS: return QByteArrayLiteral("Windows");
    case PEARE_PLATFORM_OS2: return QByteArrayLiteral("OS/2");
    case PEARE_PLATFORM_OTHER: return QByteArrayLiteral("Other");
    default: return {};
    }
}

QString sanitizeFileName(QString value)
{
    static const QString invalid = QStringLiteral("<>:\\|?*\"/");
    for (QChar& c : value) if (invalid.contains(c) || c.unicode() < 32) c = QLatin1Char('_');
    value = value.trimmed();
    while (value.endsWith(QLatin1Char('.'))) value.chop(1);
    return value.isEmpty() ? QStringLiteral("resource") : value;
}

QString fileIdentityKey(const QString& path)
{
    const QFileInfo info(path);
    QString resolved = info.canonicalFilePath();
    if (resolved.isEmpty()) {
        const QString parent = QFileInfo(info.absolutePath()).canonicalFilePath();
        resolved = parent.isEmpty() ? info.absoluteFilePath() : QDir(parent).filePath(info.fileName());
    }
#ifdef Q_OS_WIN
    resolved = resolved.toCaseFolded();
#endif
    return resolved;
}

QString uniquePath(const QString& path)
{
    if (!QFileInfo::exists(path)) return path;
    const QFileInfo info(path);
    const QString dir = info.absolutePath();
    const QString stem = info.completeBaseName();
    const QString suffix = info.completeSuffix();
    for (int n = 2; ; ++n) {
        const QString name = suffix.isEmpty()
            ? QStringLiteral("%1_%2").arg(stem).arg(n)
            : QStringLiteral("%1_%2.%3").arg(stem).arg(n).arg(suffix);
        const QString candidate = QDir(dir).filePath(name);
        if (!QFileInfo::exists(candidate)) return candidate;
    }
}

QString originalExtension(const QString& type, const QByteArray& payload,
                          const QString& identifier)
{
    const QString existing = QFileInfo(identifier).suffix();
    if (!existing.isEmpty()) return QLatin1Char('.') + existing;
    const QString t = type.trimmed().toUpper();
    if (t == QStringLiteral("PE_MODULE")) return QStringLiteral(".image");
    if (t == QStringLiteral("XUIZ_CONTAINER") || payload.startsWith("XUIZ")) return QStringLiteral(".xzp");
    if (t.contains(QStringLiteral("BITMAP"))) return QStringLiteral(".bmp");
    if (t.contains(QStringLiteral("GROUP_ICON")) || t == QStringLiteral("RT_ICON") || t == QStringLiteral("ICON")) return QStringLiteral(".ico");
    if (t.contains(QStringLiteral("GROUP_CURSOR")) || t == QStringLiteral("RT_CURSOR") || t == QStringLiteral("CURSOR")) return QStringLiteral(".cur");
    if (t.contains(QStringLiteral("FONT"))) return QStringLiteral(".fnt");
    if (t.contains(QStringLiteral("STRING")) || t.contains(QStringLiteral("MENU")) || t.contains(QStringLiteral("DIALOG")) || t.contains(QStringLiteral("MESSAGE"))) return QStringLiteral(".bin");
    if (payload.startsWith("BM")) return QStringLiteral(".bmp");
    if (payload.startsWith("\x89PNG\r\n\x1a\n")) return QStringLiteral(".png");
    return QStringLiteral(".bin");
}

Resource::Resource(peare_resource_handle handle) : handle_(handle) {}
Resource::Resource(QByteArray payload, ResourceContext context)
    : rawPayload_(std::move(payload)), rawContext_(std::move(context)), rawValid_(true) {}
Resource::~Resource() { if (handle_) peare_resource_destroy(handle_); }
Resource::Resource(Resource&& other) noexcept
    : handle_(other.handle_), rawPayload_(std::move(other.rawPayload_)),
      rawContext_(std::move(other.rawContext_)), rawValid_(other.rawValid_)
{
    other.handle_ = nullptr;
    other.rawValid_ = false;
}
Resource& Resource::operator=(Resource&& other) noexcept
{
    if (this != &other) {
        if (handle_) peare_resource_destroy(handle_);
        handle_ = other.handle_;
        rawPayload_ = std::move(other.rawPayload_);
        rawContext_ = std::move(other.rawContext_);
        rawValid_ = other.rawValid_;
        other.handle_ = nullptr;
        other.rawValid_ = false;
    }
    return *this;
}

QByteArray Resource::payload() const
{
    fullPayloadRequests.fetch_add(1, std::memory_order_relaxed);
    if (rawValid_) return rawPayload_;
    peare_blob blob{};
    if (!handle_ || peare_resource_get_payload(handle_, &blob) != PEARE_STATUS_OK) return {};
    QByteArray result(reinterpret_cast<const char*>(blob.bytes), static_cast<int>(blob.length));
    peare_blob_free(&blob);
    return result;
}

peare_status Resource::read(quint64 offset, char* buffer, size_t capacity,
                            size_t* bytesRead) const
{
    if (!bytesRead || (capacity && !buffer)) return PEARE_STATUS_INVALID_ARGUMENT;
    *bytesRead = 0;
    if (rawValid_) {
        const size_t size = size_t(rawPayload_.size());
        if (offset > size) return PEARE_STATUS_OUT_OF_RANGE;
        const size_t count = std::min(capacity, size - size_t(offset));
        if (count) std::memcpy(buffer, rawPayload_.constData() + size_t(offset), count);
        *bytesRead = count;
        return PEARE_STATUS_OK;
    }
    if (!handle_) return PEARE_STATUS_INVALID_HANDLE;
    return peare_resource_read(handle_, offset,
                               reinterpret_cast<uint8_t*>(buffer), capacity, bytesRead);
}

QStringList Resource::convertedExtensions(const Session* session) const
{
    const ResourceContext resourceContext = context();
    QStringList result;
    if (resourceContext.isContainer)
        return result;
    const QByteArray bytes = payload();
    const QByteArray platform = platformContextUtf8(resourceContext.platform);
    const QByteArray type = resourceContext.type.toUtf8();
    ResourceResolverContext resolver(session);
    peare_blob_array array{};
    const peare_status decoderStatus = peare_decoder_get_converted_extensions(
        reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()),
        platform.isEmpty() ? nullptr : platform.constData(), type.constData(),
        session ? resolveResource : nullptr, session ? &resolver : nullptr, &array);
    if (decoderStatus == PEARE_STATUS_OK) {
        for (size_t i = 0; i < array.count; ++i) result.push_back(blobToString(array.items[i]));
        peare_blob_array_free(&array);
        return result;
    }
    peare_blob_array_free(&array);
    array = {};
    if (!handle_ || peare_resource_get_converted_extensions(handle_, &array) != PEARE_STATUS_OK) return result;
    for (size_t i=0;i<array.count;++i) result.push_back(blobToString(array.items[i]));
    peare_resource_conversion_array_free(&array); return result;
}

QVector<QByteArray> Resource::convert(const QString& extension, const Session* session) const
{
    QVector<QByteArray> result;
    const QByteArray bytes = payload();
    const ResourceContext resourceContext = context();
    const QByteArray platform = platformContextUtf8(resourceContext.platform);
    const QByteArray type = resourceContext.type.toUtf8();
    const QByteArray ext = extension.toUtf8();
    ResourceResolverContext resolver(session);
    peare_blob_array array{};
    const peare_status decoderStatus = peare_decoder_convert_resource(
        reinterpret_cast<const uint8_t*>(bytes.constData()), size_t(bytes.size()),
        platform.isEmpty() ? nullptr : platform.constData(), type.constData(), ext.constData(),
        session ? resolveResource : nullptr, session ? &resolver : nullptr, &array);
    if (decoderStatus == PEARE_STATUS_OK) {
        for (size_t i = 0; i < array.count; ++i)
            result.push_back(QByteArray(reinterpret_cast<const char*>(array.items[i].bytes),
                                        int(array.items[i].length)));
        peare_blob_array_free(&array);
        return result;
    }
    peare_blob_array_free(&array);
    array = {};
    if (!handle_ || peare_resource_convert(handle_, ext.constData(), &array) != PEARE_STATUS_OK) return result;
    for (size_t i=0;i<array.count;++i) result.push_back(QByteArray(reinterpret_cast<const char*>(array.items[i].bytes), int(array.items[i].length)));
    peare_resource_conversion_array_free(&array); return result;
}

ResourceContext Resource::context(peare_status* status) const
{
    if (status) *status = PEARE_STATUS_OK;
    if (rawValid_) return rawContext_;
    ResourceContext result;
    peare_resource_context context{};
    const peare_status readStatus = handle_ ? peare_resource_get_context(handle_, &context)
                                           : PEARE_STATUS_INVALID_HANDLE;
    if (status) *status = readStatus;
    if (readStatus != PEARE_STATUS_OK) {
        peare_resource_context_free(&context);
        return result;
    }
    result.containerFormat = context.container_format;
    result.platform = context.platform;
    result.sourceName = blobToString(context.source_name_utf8);
    result.type = blobToString(context.type_utf8);
    result.identifier = blobToString(context.identifier_utf8);
    result.language = blobToString(context.language_utf8);
    result.codepage = context.codepage;
    result.dataOffset = context.data_offset;
    result.dataSize = context.data_size;
    result.baseId = context.base_id;
    result.isContainer = context.is_container != 0;
    peare_resource_context_free(&context);
    return result;
}

std::unique_ptr<Session> Session::openNested(size_t folder, size_t resource) const
{
    return openNested(folder, resource, password_, tibxPrivateKey_, nullptr, tibxKeyPassphrase_);
}

std::unique_ptr<Session> Session::openNested(size_t folder, size_t resource,
                                             const QString& password, const QByteArray& tibxPrivateKey,
                                             peare_status* status, const QString& tibxKeyPassphrase) const
{
    if (status) *status = PEARE_STATUS_INVALID_HANDLE;
    if (!handle_) return nullptr;
    peare_resource_handle rh = nullptr;
    peare_status result = peare_opener_open_resource_at(handle_, folder, resource, &rh);
    if (result != PEARE_STATUS_OK || !rh) {
        if (status) *status = result;
        return nullptr;
    }
    peare_source_handle src = nullptr;
    std::unique_ptr<Session> child(new Session());
    result = peare_resource_get_source(rh, &src);
    if (result == PEARE_STATUS_OK && src && child->handle_) {
        child->password_ = password;
        child->tibxPrivateKey_ = QByteArray(tibxPrivateKey.constData(), tibxPrivateKey.size());
        child->tibxKeyPassphrase_ = tibxKeyPassphrase;
        QByteArray passwordUtf8 = password.toUtf8();
        result = peare_opener_set_password(child->handle_, password.isNull() ? nullptr : passwordUtf8.constData());
        passwordUtf8.fill(0);
        if (result == PEARE_STATUS_OK)
            result = peare_opener_set_tibx_private_key(child->handle_,
                reinterpret_cast<const uint8_t*>(child->tibxPrivateKey_.constData()),
                static_cast<size_t>(child->tibxPrivateKey_.size()));
        if (result == PEARE_STATUS_OK)
            result = setTibxKeyPassphrase(child->handle_, child->tibxKeyPassphrase_);
        if (result == PEARE_STATUS_OK) result = peare_opener_open(child->handle_, src);
        child->lastStatus_ = result;
        child->open_ = result == PEARE_STATUS_OK;
    } else if (result == PEARE_STATUS_OK) {
        result = child->handle_ ? PEARE_STATUS_INTERNAL_ERROR : PEARE_STATUS_INVALID_HANDLE;
    }
    if (src)
        peare_source_destroy(src);
    peare_resource_destroy(rh);
    if (child->open_) {
        const size_t folders = child->folderCount(&result);
        if (status) *status = result;
        if (result != PEARE_STATUS_OK || folders == 0) return nullptr;
    } else {
        if (status) *status = result;
        return nullptr;
    }
    return child;
}

Session::Session() { peare_opener_create(&handle_); }
Session::~Session() {
    if (handle_) peare_opener_destroy(handle_);
    password_.fill(QChar(0));
    tibxPrivateKey_.fill(0);
    tibxKeyPassphrase_.fill(QChar(0));
}
void Session::swap(Session& other) noexcept
{
    std::swap(handle_, other.handle_);
    std::swap(open_, other.open_);
    std::swap(lastStatus_, other.lastStatus_);
    password_.swap(other.password_);
    tibxPrivateKey_.swap(other.tibxPrivateKey_);
    tibxKeyPassphrase_.swap(other.tibxKeyPassphrase_);
}
SessionLocation::~SessionLocation()
{
    password.fill(QChar(0));
    privateKey.fill(0);
    keyPassphrase.fill(QChar(0));
}

bool SessionPath::unchanged() const
{
    const QFileInfo info(sourcePath);
    if (!info.exists() || info.lastModified() != sourceModified) return false;
    if (!info.isDir()) return info.size() == sourceSize;
    peare_container_format format = PEARE_CONTAINER_UNKNOWN;
    return peare_opener_probe_directory(sourcePath.toUtf8().constData(), &format) == PEARE_STATUS_OK &&
           format != PEARE_CONTAINER_UNKNOWN;
}

std::unique_ptr<Session> openSessionPath(const SessionPath& path, peare_status* status, QString* error,
                                       const std::function<bool()>& interrupted)
{
    auto fail = [&](peare_status result, const QString& reason) -> std::unique_ptr<Session> {
        if (status) *status = result;
        if (error) *error = reason;
        return {};
    };
    std::vector<int> chain;
    for (int id = path.target; ; id = path.sources[size_t(id)].parent) {
        if (id < 0 || size_t(id) >= path.sources.size())
            return fail(PEARE_STATUS_INVALID_ARGUMENT, QStringLiteral("Invalid source ancestry"));
        chain.push_back(id);
        const int parent = path.sources[size_t(id)].parent;
        if (parent == -1 && id == 0) break;
        if (parent < 0 || parent >= id)
            return fail(PEARE_STATUS_INVALID_ARGUMENT, QStringLiteral("Invalid source ancestry"));
    }
    if (!path.unchanged())
        return fail(PEARE_STATUS_INTEGRITY_FAILED, QStringLiteral("The source changed. Reopen it before browsing."));
    std::reverse(chain.begin(), chain.end());
    std::unique_ptr<Session> session;
    for (int id : chain) {
        if (interrupted && interrupted())
            return fail(PEARE_STATUS_NOT_OPEN, QStringLiteral("Opening stopped"));
        const auto& location = path.sources[size_t(id)];
        if (!location.error.isEmpty()) return fail(PEARE_STATUS_NOT_OPEN, location.error);
        if (!session) {
            session.reset(new Session());
            QString reason;
            if (!session->openFile(path.sourcePath, &reason, location.password, location.privateKey, location.keyPassphrase))
                return fail(session->lastStatus(), reason);
        } else {
            peare_status result = PEARE_STATUS_OK;
            auto resource = session->openResource(location.folder, location.index, &result);
            if (result != PEARE_STATUS_OK) return fail(result, statusText(result));
            const auto context = resource.context(&result);
            if (result != PEARE_STATUS_OK) return fail(result, statusText(result));
            const auto& expected = location.expected;
            if (context.identifier != expected.identifier || context.type != expected.type ||
                context.language != expected.language || context.dataSize != expected.dataSize)
                return fail(PEARE_STATUS_INTEGRITY_FAILED, QStringLiteral("The resource changed after selection"));
            auto child = session->openNested(location.folder, location.index, location.password,
                location.privateKey, &result, location.keyPassphrase);
            if (!child) return fail(result, result == PEARE_STATUS_OK ? QString() : statusText(result));
            session = std::move(child);
        }
    }
    if (!path.unchanged())
        return fail(PEARE_STATUS_INTEGRITY_FAILED, QStringLiteral("The source changed. Reopen it before browsing."));
    if (status) *status = PEARE_STATUS_OK;
    if (error) error->clear();
    return session;
}

bool Session::openFile(const QString& path, QString* error, const QString& password,
                       const QByteArray& tibxPrivateKey, const QString& tibxKeyPassphrase)
{
    if (!handle_ && peare_opener_create(&handle_) != PEARE_STATUS_OK) return false;
    QByteArray nextKey(tibxPrivateKey.constData(), tibxPrivateKey.size());
    const QString nextPassphrase = tibxKeyPassphrase;
    open_ = false;
    password_.fill(QChar(0));
    password_ = password;
    tibxPrivateKey_.fill(0);
    tibxPrivateKey_.swap(nextKey);
    tibxKeyPassphrase_.fill(QChar(0));
    tibxKeyPassphrase_ = nextPassphrase;
    if (!password_.isNull()) {
        QByteArray passwordUtf8 = password_.toUtf8();
        lastStatus_ = peare_opener_set_password(handle_, passwordUtf8.constData());
        passwordUtf8.fill(0);
        if (lastStatus_ != PEARE_STATUS_OK) return false;
    } else {
        lastStatus_ = peare_opener_set_password(handle_, nullptr);
        if (lastStatus_ != PEARE_STATUS_OK) return false;
    }
    lastStatus_ = peare_opener_set_tibx_private_key(handle_,
        reinterpret_cast<const uint8_t*>(tibxPrivateKey_.constData()),
        static_cast<size_t>(tibxPrivateKey_.size()));
    if (lastStatus_ != PEARE_STATUS_OK) return false;
    lastStatus_ = setTibxKeyPassphrase(handle_, tibxKeyPassphrase_);
    if (lastStatus_ != PEARE_STATUS_OK) return false;
    const QByteArray utf8 = path.toUtf8();
    lastStatus_ = peare_opener_open_file(handle_, utf8.constData());
    open_ = lastStatus_ == PEARE_STATUS_OK;
    if (!open_ && error) *error = statusText(lastStatus_);
    return open_;
}
void Session::close()
{
    if (handle_) peare_opener_close(handle_);
    password_.fill(QChar(0));
    password_.clear();
    tibxPrivateKey_.fill(0);
    tibxPrivateKey_.clear();
    tibxKeyPassphrase_.fill(QChar(0));
    tibxKeyPassphrase_.clear();
    open_ = false;
    lastStatus_ = PEARE_STATUS_NOT_OPEN;
}
peare_container_format Session::containerFormat() const
{
    peare_container_format format = PEARE_CONTAINER_UNKNOWN;
    return handle_ && peare_opener_get_container_format(handle_, &format) == PEARE_STATUS_OK
        ? format : PEARE_CONTAINER_UNKNOWN;
}
QString Session::description() const
{
    peare_blob b{};
    if (!handle_ || peare_opener_get_description(handle_, &b) != PEARE_STATUS_OK) return {};
    const QString result = blobToString(b);
    peare_blob_free(&b);
    return result;
}
QStringList Session::sourceFiles(peare_status* status) const
{
    QStringList paths;
    size_t count = 0;
    peare_status result = peare_opener_get_source_file_count(handle_, &count);
    for (size_t index = 0; result == PEARE_STATUS_OK && index < count; ++index) {
        peare_blob path{};
        result = peare_opener_get_source_file_path(handle_, index, &path);
        if (result == PEARE_STATUS_OK) paths.append(blobToString(path));
        peare_blob_free(&path);
    }
    if (status) *status = result;
    return result == PEARE_STATUS_OK ? paths : QStringList();
}

size_t Session::folderCount(peare_status* status) const
{
    size_t count = 0;
    const peare_status result = handle_ ? peare_opener_get_folder_count(handle_, &count) : PEARE_STATUS_INVALID_HANDLE;
    if (status) *status = result;
    return result == PEARE_STATUS_OK ? count : 0;
}
QString Session::folderType(size_t folder, peare_status* status) const
{
    peare_blob name{};
    const peare_status result = handle_ ? peare_opener_get_folder_type(handle_, folder, &name) : PEARE_STATUS_INVALID_HANDLE;
    if (status) *status = result;
    const QString text = result == PEARE_STATUS_OK ? blobToString(name) : QString();
    peare_blob_free(&name);
    return text;
}
size_t Session::resourceCount(size_t folder, peare_status* status) const
{
    size_t count = 0;
    const peare_status result = handle_ ? peare_opener_get_resource_count(handle_, folder, &count) : PEARE_STATUS_INVALID_HANDLE;
    if (status) *status = result;
    return result == PEARE_STATUS_OK ? count : 0;
}
Resource Session::openResource(size_t folder, size_t resource, peare_status* status) const
{
    peare_resource_handle handle = nullptr;
    const peare_status result = handle_ ? peare_opener_open_resource_at(handle_, folder, resource, &handle) : PEARE_STATUS_INVALID_HANDLE;
    if (status) *status = result;
    Resource opened(handle);
    if (result != PEARE_STATUS_OK) return {};
    return opened;
}

Resource Session::findResource(const QString& type, const QString& identifier, const QString& language) const
{
    peare_resource_handle h = nullptr;
    const QByteArray t = type.toUtf8(), i = identifier.toUtf8(), l = language.toUtf8();
    if (!handle_ || peare_opener_find_resource(handle_, t.constData(), i.constData(),
            l.isEmpty() ? nullptr : l.constData(), &h) != PEARE_STATUS_OK) return {};
    return Resource(h);
}

static QVector<quint16> groupChildIds(const QByteArray& payload, bool cursor)
{
    QVector<quint16> ids;
    if (payload.size() < 6) return ids;
    const quint16 count = qFromLittleEndian<quint16>(reinterpret_cast<const uchar*>(payload.constData()+4));
    const int stride = cursor ? 14 : 14;
    for (quint16 n=0; n<count; ++n) {
        const int off = 6 + int(n)*stride;
        if (off + stride > payload.size()) break;
        ids.push_back(qFromLittleEndian<quint16>(reinterpret_cast<const uchar*>(payload.constData()+off+12)));
    }
    return ids;
}

Preview decode(const Resource& resource, const Session* session)
{
    Preview result;
    if (!resource.isValid()) { result.error=QStringLiteral("Invalid resource"); return result; }
    const QByteArray payload = resource.payload();
    const ResourceContext context = resource.context();
    const QByteArray platform = platformContextUtf8(context.platform);
    const QByteArray type = context.type.toUtf8();
    const char* platformArg = platform.isEmpty() ? nullptr : platform.constData();
    const char* typeArg = type.isEmpty() ? nullptr : type.constData();
    peare_blob_array pngs{};
    peare_status imageStatus;
    if (session) {
        ResourceResolverContext resolver(session);
        imageStatus = peare_decode_images_with_resolver(
            reinterpret_cast<const uint8_t*>(payload.constData()), size_t(payload.size()),
            platformArg, type.constData(), resolveResource, &resolver, &pngs);
    } else {
        imageStatus = peare_decode_images(
            reinterpret_cast<const uint8_t*>(payload.constData()), static_cast<size_t>(payload.size()),
            platformArg, typeArg, &pngs);
    }
    if (imageStatus==PEARE_STATUS_OK) {
        for (size_t i=0;i<pngs.count;++i) {
            QByteArray png(reinterpret_cast<const char*>(pngs.items[i].bytes),static_cast<int>(pngs.items[i].length));
            QImage image; image.loadFromData(png,"PNG");
            if (!image.isNull()) { result.pngs.push_back(png); result.images.push_back(image); }
        }
    }
    peare_blob_array texts{};
    const peare_status textStatus=peare_decode_texts(
        reinterpret_cast<const uint8_t*>(payload.constData()), static_cast<size_t>(payload.size()),
        platformArg, typeArg, &texts);
    if (textStatus==PEARE_STATUS_OK) {
        QStringList parts;
        for (size_t i=0;i<texts.count;++i) {
            QByteArray text(reinterpret_cast<const char*>(texts.items[i].bytes),static_cast<int>(texts.items[i].length));
            result.texts.push_back(text); parts.push_back(QString::fromUtf8(text));
        }
        result.text=parts.join(QStringLiteral("\r\n"));
    }
    peare_blob_array_free(&pngs); peare_blob_array_free(&texts);

    const QString normalizedType = context.type.trimmed().toUpper();
    if (session && (normalizedType == QStringLiteral("RT_GROUP_ICON") || normalizedType == QStringLiteral("RT_GROUP_CURSOR"))) {
        const bool cursor = normalizedType == QStringLiteral("RT_GROUP_CURSOR");
        const QString childType = cursor ? QStringLiteral("RT_CURSOR") : QStringLiteral("RT_ICON");
        for (quint16 id : groupChildIds(payload, cursor)) {
            Resource child = session->findResource(childType, QStringLiteral("#%1").arg(id), context.language);
            if (!child.isValid()) child = session->findResource(childType, QStringLiteral("#%1").arg(id));
            if (!child.isValid()) continue;
            Preview decoded = decode(child, nullptr);
            result.images += decoded.images;
            result.pngs += decoded.pngs;
        }
    }

    if (result.images.isEmpty() && result.text.isEmpty() &&
        imageStatus!=PEARE_STATUS_NOT_APPLICABLE && textStatus!=PEARE_STATUS_NOT_APPLICABLE)
        result.error=statusText(imageStatus==PEARE_STATUS_DECODE_FAILED?imageStatus:textStatus);
    return result;
}

bool getUnsigned(const Resource& resource, peare_info_id id, quint64* value, const QString& resourceTypeOverride)
{
    if (!value) return false; *value=0; peare_value v{};
    const QByteArray payload = resource.payload();
    const ResourceContext context = resource.context();
    const QByteArray platform = platformContextUtf8(context.platform);
    const QByteArray type = (resourceTypeOverride.isEmpty() ? context.type : resourceTypeOverride).toUtf8();
    const peare_status s=peare_get_info(
        reinterpret_cast<const uint8_t*>(payload.constData()), static_cast<size_t>(payload.size()),
        platform.isEmpty() ? nullptr : platform.constData(),
        type.isEmpty() ? nullptr : type.constData(), id, &v);
    if (s!=PEARE_STATUS_OK || v.type!=PEARE_VALUE_UINT64) { peare_value_free(&v); return false; }
    *value=v.value.unsigned_value; peare_value_free(&v); return true;
}

QImage renderFont(const Resource& resource, const QString& text, quint32 scale, quint32 padding,
                  quint32 foregroundRgba, quint32 backgroundRgba,
                  const QString& resourceTypeOverride)
{
    peare_font_render_options options{scale,padding,foregroundRgba,backgroundRgba};
    peare_blob png{}; const QByteArray utf8=text.toUtf8();
    const QByteArray payload = resource.payload();
    const ResourceContext context = resource.context();
    const QByteArray platform = platformContextUtf8(context.platform);
    const QByteArray type = (resourceTypeOverride.isEmpty() ? context.type : resourceTypeOverride).toUtf8();
    if (peare_font_render_with_codepage(
            reinterpret_cast<const uint8_t*>(payload.constData()), static_cast<size_t>(payload.size()),
            platform.isEmpty() ? nullptr : platform.constData(),
            type.isEmpty() ? nullptr : type.constData(), context.codepage,
            utf8.constData(), &options, &png)!=PEARE_STATUS_OK) return {};
    QImage image; image.loadFromData(png.bytes,static_cast<int>(png.length),"PNG"); peare_blob_free(&png); return image;
}

QImage renderFontGlyph(const Resource& resource, quint32 glyphIndex, quint32 scale,
                       quint32 padding, quint32 foregroundRgba, quint32 backgroundRgba,
                       const QString& resourceTypeOverride)
{
    peare_font_render_options options{scale, padding, foregroundRgba, backgroundRgba};
    peare_blob png{};
    const QByteArray payload = resource.payload();
    const ResourceContext context = resource.context();
    const QByteArray platform = platformContextUtf8(context.platform);
    const QByteArray type = (resourceTypeOverride.isEmpty() ? context.type : resourceTypeOverride).toUtf8();
    if (peare_font_render_glyph_index_with_codepage(
            reinterpret_cast<const uint8_t*>(payload.constData()), size_t(payload.size()),
            platform.isEmpty() ? nullptr : platform.constData(),
            type.isEmpty() ? nullptr : type.constData(), context.codepage, glyphIndex, &options,
            &png) != PEARE_STATUS_OK)
        return {};
    QImage image;
    image.loadFromData(png.bytes, int(png.length), "PNG");
    peare_blob_free(&png);
    return image;
}

QVector<QImage> renderFontGlyphs(const Resource& resource, const QVector<quint32>& glyphIndexes,
                                quint32 scale, quint32 padding, quint32 foregroundRgba,
                                quint32 backgroundRgba,
                                const QString& resourceTypeOverride)
{
    peare_font_render_options options{scale, padding, foregroundRgba, backgroundRgba};
    const QByteArray payload = resource.payload();
    const ResourceContext context = resource.context();
    const QByteArray platform = platformContextUtf8(context.platform);
    const QByteArray type = (resourceTypeOverride.isEmpty() ? context.type : resourceTypeOverride).toUtf8();
    peare_blob_array pngs{};
    if (peare_font_render_glyph_indexes_with_codepage(
            reinterpret_cast<const uint8_t*>(payload.constData()), size_t(payload.size()),
            platform.isEmpty() ? nullptr : platform.constData(),
            type.isEmpty() ? nullptr : type.constData(), context.codepage,
            glyphIndexes.constData(), size_t(glyphIndexes.size()), &options, &pngs) !=
        PEARE_STATUS_OK)
        return {};
    QVector<QImage> images;
    images.reserve(int(pngs.count));
    for (size_t i = 0; i < pngs.count; ++i) {
        QImage image;
        image.loadFromData(pngs.items[i].bytes, int(pngs.items[i].length), "PNG");
        if (image.isNull()) {
            peare_blob_array_free(&pngs);
            return {};
        }
        images.push_back(std::move(image));
    }
    peare_blob_array_free(&pngs);
    return images;
}

QVector<QByteArray> fontCollectionFaces(const Resource& resource)
{
    const QByteArray payload = resource.payload();
    peare_blob_array faces{};
    if (peare_font_get_collection_faces(
            reinterpret_cast<const uint8_t*>(payload.constData()), size_t(payload.size()),
            &faces) != PEARE_STATUS_OK)
        return {};
    QVector<QByteArray> result;
    result.reserve(int(faces.count));
    for (size_t i = 0; i < faces.count; ++i)
        result.push_back(QByteArray(reinterpret_cast<const char*>(faces.items[i].bytes),
                                    int(faces.items[i].length)));
    peare_blob_array_free(&faces);
    return result;
}

bool fontSupportsText(const Resource& resource, const QString& text, bool* supported,
                      const QString& resourceTypeOverride)
{
    if (!supported) return false;
    *supported = false;
    const QByteArray payload = resource.payload();
    const ResourceContext context = resource.context();
    const QByteArray platform = platformContextUtf8(context.platform);
    const QByteArray type = (resourceTypeOverride.isEmpty() ? context.type : resourceTypeOverride).toUtf8();
    const QByteArray utf8 = text.toUtf8();
    int result = 0;
    if (peare_font_supports_text_with_codepage(
            reinterpret_cast<const uint8_t*>(payload.constData()), size_t(payload.size()),
            platform.isEmpty() ? nullptr : platform.constData(),
            type.isEmpty() ? nullptr : type.constData(), context.codepage,
            utf8.constData(), &result) != PEARE_STATUS_OK)
        return false;
    *supported = result != 0;
    return true;
}

FontCodepoints fontCodepoints(const Resource& resource, const QString& resourceTypeOverride)
{
    FontCodepoints result;
    const QByteArray payload = resource.payload();
    const ResourceContext context = resource.context();
    const QByteArray platform = platformContextUtf8(context.platform);
    const QByteArray type = (resourceTypeOverride.isEmpty() ? context.type : resourceTypeOverride).toUtf8();
    peare_font_codepoint_array codepoints{};
    if (peare_font_get_codepoints_with_codepage(
            reinterpret_cast<const uint8_t*>(payload.constData()), size_t(payload.size()),
            platform.isEmpty() ? nullptr : platform.constData(),
            type.isEmpty() ? nullptr : type.constData(), context.codepage,
            &codepoints) == PEARE_STATUS_OK) {
        result.usesGlyphIndexes = codepoints.glyph_index_mode != 0;
        result.values.reserve(int(codepoints.count));
        for (size_t i = 0; i < codepoints.count; ++i)
            result.values.push_back(codepoints.items[i]);
    }
    peare_font_codepoint_array_free(&codepoints);
    return result;
}

} // namespace pearegui

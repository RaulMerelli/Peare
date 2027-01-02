#include "peare/peare_opener.h"
#include "opener/OpenerSession.h"
#include "opener/api/PeareResourceSnapshot.h"
#include "opener/PeImageExport.h"
#include "opener/fs/QFileByteStore.h"
#include "opener/fs/SparseBundleDisk.h"
#include "opener/fs/AcronisRestoredStore.h"
#include <QByteArray>
#include <QString>
#include <QFileInfo>
#include <climits>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
struct SessionState { peare::OpenerSession session; peare::fs::ByteStorePtr sourceGuard; };
struct peare_opener_handle_s {
    std::shared_ptr<SessionState> state;
    QString password;
    QByteArray tibxPrivateKey;
    QString tibxKeyPassphrase;
    std::uint64_t veeamRestorePoint = 0;
};

// A source to be opened. Exactly one backing is used: a file path, a lazy
// layer-backed store (a resource's content window), or an in-memory array.
// peare_opener_open consumes it; the caller cannot tell which backing it holds.
struct peare_source_handle_s {
    bool isFile = false;
    QString filePath;
    peare::fs::ByteStorePtr store;
    peare::fs::ByteStorePtr sourceGuard;
    QByteArray bytes;
    QString name;
    QString subPath;  // non-empty: reopen `store` (a filesystem image) at this dir
};

namespace {
class CallbackStore final : public peare::fs::IByteStore {
public:
    CallbackStore(std::int64_t length, void* context, peare_source_read_callback read,
                  peare_source_release_callback release)
        : length_(length), context_(context), read_(read), release_(release) {}
    ~CallbackStore() override { if (owned_ && release_) release_(context_); }
    void takeOwnership() { owned_ = true; }
    std::int64_t capacity() const override { return length_; }
    bool validate() const override { return !failed_.load(); }
    int read(std::int64_t pos, std::uint8_t* dst, int count) const override {
        if (!validate() || pos < 0 || count < 0 || (count && !dst)) return -1;
        if (!count || pos >= length_) return 0;
        const int amount = static_cast<int>(std::min<std::int64_t>(count, length_ - pos));
        int done = 0;
        while (done < amount) {
            std::size_t got = 0;
            peare_status status;
            try {
                status = read_(context_, static_cast<std::uint64_t>(pos + done), dst + done,
                               static_cast<std::size_t>(amount - done), &got);
            } catch (...) {
                failed_.store(true);
                return -1;
            }
            if (status != PEARE_STATUS_OK || !got || got > static_cast<std::size_t>(amount - done)) {
                failed_.store(true);
                return -1;
            }
            done += static_cast<int>(got);
        }
        return validate() ? done : -1;
    }
private:
    std::int64_t length_;
    void* context_;
    peare_source_read_callback read_;
    peare_source_release_callback release_;
    bool owned_ = false;
    mutable std::atomic<bool> failed_{false};
};

class SourceSetGuard final : public peare::fs::IByteStore {
public:
    explicit SourceSetGuard(std::vector<peare::fs::ByteStorePtr> stores) : stores_(std::move(stores)) {}
    std::int64_t capacity() const override { return 0; }
    int read(std::int64_t, std::uint8_t*, int) const override { return -1; }
    bool validate() const override {
        for (const auto& store : stores_) if (!store || !store->validate()) return false;
        return true;
    }
private:
    std::vector<peare::fs::ByteStorePtr> stores_;
};

class PhysicalSourceGuard final : public peare::fs::IByteStore {
public:
    PhysicalSourceGuard(peare::fs::ByteStorePtr parent, const QStringList& paths)
        : parent_(std::move(parent)) {
        const auto inherited = std::dynamic_pointer_cast<PhysicalSourceGuard>(parent_);
        if (inherited) paths_ = inherited->paths();
        for (const QString& path : paths) {
            const QFileInfo info(path);
            const QString canonical = info.canonicalFilePath();
            const QString resolved = canonical.isEmpty() ? info.absoluteFilePath() : canonical;
#ifdef Q_OS_WIN
            if (!paths_.contains(resolved, Qt::CaseInsensitive)) paths_.append(resolved);
#else
            if (!paths_.contains(resolved)) paths_.append(resolved);
#endif
        }
    }
    std::int64_t capacity() const override { return 0; }
    int read(std::int64_t, std::uint8_t*, int) const override { return -1; }
    bool validate() const override { return !parent_ || parent_->validate(); }
    const QStringList& paths() const { return paths_; }
private:
    peare::fs::ByteStorePtr parent_;
    QStringList paths_;
};

QStringList sourceFiles(const peare::fs::ByteStorePtr& guard) {
    const auto physical = std::dynamic_pointer_cast<PhysicalSourceGuard>(guard);
    return physical ? physical->paths() : QStringList();
}

bool guardValid(const void* guard) {
    const auto* store = static_cast<const peare::fs::ByteStorePtr*>(guard);
    return !store || !*store || (*store)->validate();
}

peare_status copyBytes(const char* data, size_t length, peare_blob* out) {
    if (!out) return PEARE_STATUS_INVALID_ARGUMENT;
    out->bytes=nullptr; out->length=0;
    if (!length) return PEARE_STATUS_OK;
    auto* copy=static_cast<uint8_t*>(std::malloc(length));
    if (!copy) return PEARE_STATUS_ALLOCATION_FAILED;
    std::memcpy(copy,data,length); out->bytes=copy; out->length=length; return PEARE_STATUS_OK;
}
peare_status copyStore(const peare::fs::IByteStore& store, peare_blob* out) {
    if (!out) return PEARE_STATUS_INVALID_ARGUMENT;
    out->bytes = nullptr; out->length = 0;
    const std::int64_t capacity = store.capacity();
    if (capacity < 0 || static_cast<std::uint64_t>(capacity) >
        std::numeric_limits<size_t>::max()) return PEARE_STATUS_ALLOCATION_FAILED;
    const size_t length = static_cast<size_t>(capacity);
    if (!length)
        return store.validate() ? PEARE_STATUS_OK : PEARE_STATUS_INTEGRITY_FAILED;
    auto* copy = static_cast<std::uint8_t*>(std::malloc(length));
    if (!copy) return PEARE_STATUS_ALLOCATION_FAILED;
    if (!store.copyTo(copy, length)) {
        std::free(copy);
        return PEARE_STATUS_INTEGRITY_FAILED;
    }
    out->bytes = copy; out->length = length;
    return PEARE_STATUS_OK;
}
peare_status copyByteArray(const QByteArray& bytes, peare_blob* out) { return copyBytes(bytes.constData(),static_cast<size_t>(bytes.size()),out); }
peare_status copyUtf8(const QString& text, peare_blob* out) { return copyByteArray(text.toUtf8(),out); }
peare_container_format toCFormat(peare::ModuleFormat f)
{
    switch (f) {
    case peare::ModuleFormat::DosMZ: return PEARE_CONTAINER_DOS_MZ;
    case peare::ModuleFormat::PE: return PEARE_CONTAINER_PE;
    case peare::ModuleFormat::NE: return PEARE_CONTAINER_NE;
    case peare::ModuleFormat::LE: return PEARE_CONTAINER_LE;
    case peare::ModuleFormat::LX: return PEARE_CONTAINER_LX;
    case peare::ModuleFormat::XEX: return PEARE_CONTAINER_XEX;
    case peare::ModuleFormat::XBE: return PEARE_CONTAINER_XBE;
    case peare::ModuleFormat::XUIZ: return PEARE_CONTAINER_XUIZ;
    case peare::ModuleFormat::LIVE_PIRS: return PEARE_CONTAINER_LIVE_PIRS;
    case peare::ModuleFormat::CON: return PEARE_CONTAINER_CON;
    case peare::ModuleFormat::OS2_PACK: return PEARE_CONTAINER_OS2_PACK;
    case peare::ModuleFormat::SZDD: return PEARE_CONTAINER_SZDD;
    case peare::ModuleFormat::KWAJ: return PEARE_CONTAINER_KWAJ;
    case peare::ModuleFormat::XBCOMPRESS: return PEARE_CONTAINER_XBCOMPRESS;
    case peare::ModuleFormat::NSIS: return PEARE_CONTAINER_NSIS;
    case peare::ModuleFormat::SIEMENS_IMG: return PEARE_CONTAINER_SIEMENS_IMG;
    case peare::ModuleFormat::SIEMENS_ADONIS: return PEARE_CONTAINER_SIEMENS_ADONIS;
    case peare::ModuleFormat::GZIP: return PEARE_CONTAINER_GZIP;
    case peare::ModuleFormat::XZ: return PEARE_CONTAINER_XZ;
    case peare::ModuleFormat::LZIP: return PEARE_CONTAINER_LZIP;
    case peare::ModuleFormat::ZSTD: return PEARE_CONTAINER_ZSTD;
    case peare::ModuleFormat::BROTLI: return PEARE_CONTAINER_BROTLI;
    case peare::ModuleFormat::LZ4: return PEARE_CONTAINER_LZ4;
    case peare::ModuleFormat::ARJ: return PEARE_CONTAINER_ARJ;
    case peare::ModuleFormat::XAR: return PEARE_CONTAINER_XAR;
    case peare::ModuleFormat::SIMS3PACK: return PEARE_CONTAINER_SIM3PACK;
    case peare::ModuleFormat::SYMBIAN_SIS: return PEARE_CONTAINER_SYMBIAN_SIS;
    case peare::ModuleFormat::VEEAM_VBK: return PEARE_CONTAINER_VEEAM_VBK;
    case peare::ModuleFormat::LZMA: return PEARE_CONTAINER_LZMA;
    case peare::ModuleFormat::BZIP2: return PEARE_CONTAINER_BZIP2;
    case peare::ModuleFormat::AR: return PEARE_CONTAINER_AR;
    case peare::ModuleFormat::CPIO: return PEARE_CONTAINER_CPIO;
    case peare::ModuleFormat::UNIX_COMPRESS: return PEARE_CONTAINER_UNIX_COMPRESS;
    case peare::ModuleFormat::UUE: return PEARE_CONTAINER_UUE;
    case peare::ModuleFormat::XXE: return PEARE_CONTAINER_XXE;
    case peare::ModuleFormat::YENC: return PEARE_CONTAINER_YENC;
    case peare::ModuleFormat::MOTOROLA_SREC: return PEARE_CONTAINER_MOTOROLA_SREC;
    case peare::ModuleFormat::TI_TXT: return PEARE_CONTAINER_TI_TXT;
    case peare::ModuleFormat::TEKTRONIX_HEX: return PEARE_CONTAINER_TEKTRONIX_HEX;
    case peare::ModuleFormat::ASCII85: return PEARE_CONTAINER_ASCII85;
    case peare::ModuleFormat::ASCIIHEX: return PEARE_CONTAINER_ASCIIHEX;
    case peare::ModuleFormat::BASE64: return PEARE_CONTAINER_BASE64;
    case peare::ModuleFormat::BASE32: return PEARE_CONTAINER_BASE32;
    case peare::ModuleFormat::BASE16: return PEARE_CONTAINER_BASE16;
    case peare::ModuleFormat::QUOTED_PRINTABLE: return PEARE_CONTAINER_QUOTED_PRINTABLE;
    case peare::ModuleFormat::ZPAQ: return PEARE_CONTAINER_ZPAQ;
    case peare::ModuleFormat::ACE: return PEARE_CONTAINER_ACE;
    case peare::ModuleFormat::ALZ: return PEARE_CONTAINER_ALZ;
    case peare::ModuleFormat::EGG: return PEARE_CONTAINER_EGG;
    case peare::ModuleFormat::ISZ: return PEARE_CONTAINER_ISZ;
    case peare::ModuleFormat::INTEL_HEX: return PEARE_CONTAINER_INTEL_HEX;
    case peare::ModuleFormat::DEB: return PEARE_CONTAINER_DEB;
    case peare::ModuleFormat::RPM: return PEARE_CONTAINER_RPM;
    case peare::ModuleFormat::CHM: return PEARE_CONTAINER_CHM;
    case peare::ModuleFormat::LHA: return PEARE_CONTAINER_LHA;
    case peare::ModuleFormat::PMA: return PEARE_CONTAINER_PMA;
    case peare::ModuleFormat::PEA: return PEARE_CONTAINER_PEA;
    case peare::ModuleFormat::BLAKHOLE: return PEARE_CONTAINER_BLAKHOLE;
    case peare::ModuleFormat::UPX: return PEARE_CONTAINER_UPX;
    case peare::ModuleFormat::SBL1: return PEARE_CONTAINER_SBL1;
    case peare::ModuleFormat::ELF_FIRMWARE: return PEARE_CONTAINER_ELF_FIRMWARE;
    case peare::ModuleFormat::UEFI_FIRMWARE_VOLUME: return PEARE_CONTAINER_UEFI_FIRMWARE_VOLUME;
    case peare::ModuleFormat::SEVEN_ZIP: return PEARE_CONTAINER_SEVEN_ZIP;
    case peare::ModuleFormat::RAR4: return PEARE_CONTAINER_RAR4;
    case peare::ModuleFormat::RAR5: return PEARE_CONTAINER_RAR5;
    case peare::ModuleFormat::SIEMENS_FWF: return PEARE_CONTAINER_SIEMENS_FWF;
    case peare::ModuleFormat::SIEMENS_FSF: return PEARE_CONTAINER_SIEMENS_FSF;
    case peare::ModuleFormat::ISO9660: return PEARE_CONTAINER_ISO9660;
    case peare::ModuleFormat::DAA: return PEARE_CONTAINER_DAA;
    case peare::ModuleFormat::WIM: return PEARE_CONTAINER_WIM;
    case peare::ModuleFormat::TIBX: return PEARE_CONTAINER_TIBX;
    case peare::ModuleFormat::TIB: return PEARE_CONTAINER_TIB;
    case peare::ModuleFormat::UNREAL_PAK: return PEARE_CONTAINER_UNREAL_PAK;
    case peare::ModuleFormat::FAT: return PEARE_CONTAINER_FAT;
    case peare::ModuleFormat::LITTLEFS: return PEARE_CONTAINER_LITTLEFS;
    case peare::ModuleFormat::SPIFFS: return PEARE_CONTAINER_SPIFFS;
    case peare::ModuleFormat::JFFS2: return PEARE_CONTAINER_JFFS2;
    case peare::ModuleFormat::Erofs: return PEARE_CONTAINER_EROFS;
    case peare::ModuleFormat::F2FS: return PEARE_CONTAINER_F2FS;
    case peare::ModuleFormat::DC42: return PEARE_CONTAINER_DC42;
    case peare::ModuleFormat::DART: return PEARE_CONTAINER_DART;
    case peare::ModuleFormat::TWOIMG: return PEARE_CONTAINER_TWOIMG;
    case peare::ModuleFormat::MINIX: return PEARE_CONTAINER_MINIX;
    case peare::ModuleFormat::ROMFS: return PEARE_CONTAINER_ROMFS;
    case peare::ModuleFormat::SYSV_BFS: return PEARE_CONTAINER_SYSV_BFS;
    case peare::ModuleFormat::BEFS: return PEARE_CONTAINER_BEFS;
    case peare::ModuleFormat::REFS: return PEARE_CONTAINER_REFS;
    case peare::ModuleFormat::QNX4: return PEARE_CONTAINER_QNX4;
    case peare::ModuleFormat::QNX6: return PEARE_CONTAINER_QNX6;
    case peare::ModuleFormat::BTOA: return PEARE_CONTAINER_BTOA;
    case peare::ModuleFormat::Z85: return PEARE_CONTAINER_Z85;
    case peare::ModuleFormat::QED: return PEARE_CONTAINER_QED;
    case peare::ModuleFormat::COW: return PEARE_CONTAINER_COW;
    case peare::ModuleFormat::CSO: return PEARE_CONTAINER_CSO;
    case peare::ModuleFormat::ZSO: return PEARE_CONTAINER_ZSO;
    case peare::ModuleFormat::DAX: return PEARE_CONTAINER_DAX;
    case peare::ModuleFormat::NRG: return PEARE_CONTAINER_NRG;
    case peare::ModuleFormat::AMIGA_DMS: return PEARE_CONTAINER_AMIGA_DMS;
    case peare::ModuleFormat::BOCHS: return PEARE_CONTAINER_BOCHS;
    case peare::ModuleFormat::CLOOP: return PEARE_CONTAINER_CLOOP;
    case peare::ModuleFormat::SPARSEBUNDLE: return PEARE_CONTAINER_SPARSEBUNDLE;
    case peare::ModuleFormat::SPARSEIMAGE: return PEARE_CONTAINER_SPARSEIMAGE;
    case peare::ModuleFormat::HDX: return PEARE_CONTAINER_HDX;
    case peare::ModuleFormat::NHD: return PEARE_CONTAINER_NHD;
    case peare::ModuleFormat::PRODOS: return PEARE_CONTAINER_PRODOS;
    case peare::ModuleFormat::PASCAL: return PEARE_CONTAINER_PASCAL;
    case peare::ModuleFormat::CPM: return PEARE_CONTAINER_CPM;
    case peare::ModuleFormat::HFS: return PEARE_CONTAINER_HFS;
    case peare::ModuleFormat::MFS: return PEARE_CONTAINER_MFS;
    case peare::ModuleFormat::AMIGA_VOLUME: return PEARE_CONTAINER_AMIGA_VOLUME;
    case peare::ModuleFormat::APPLE_DOS: return PEARE_CONTAINER_APPLE_DOS;
    case peare::ModuleFormat::ACORN_DFS: return PEARE_CONTAINER_ACORN_DFS;
    case peare::ModuleFormat::WATFORD_DFS: return PEARE_CONTAINER_WATFORD_DFS;
    case peare::ModuleFormat::ADFS: return PEARE_CONTAINER_ADFS;
    case peare::ModuleFormat::JFFS: return PEARE_CONTAINER_JFFS;
    case peare::ModuleFormat::UDF: return PEARE_CONTAINER_UDF;
    case peare::ModuleFormat::UFS: return PEARE_CONTAINER_UFS;
    case peare::ModuleFormat::EXFAT: return PEARE_CONTAINER_EXFAT;
    case peare::ModuleFormat::VMDK: return PEARE_CONTAINER_VMDK;
    case peare::ModuleFormat::VHD: return PEARE_CONTAINER_VHD;
    case peare::ModuleFormat::VDI: return PEARE_CONTAINER_VDI;
    case peare::ModuleFormat::QCOW: return PEARE_CONTAINER_QCOW;
    case peare::ModuleFormat::QCOW2: return PEARE_CONTAINER_QCOW2;
    case peare::ModuleFormat::VHDX: return PEARE_CONTAINER_VHDX;
    case peare::ModuleFormat::SDI: return PEARE_CONTAINER_SDI;
    case peare::ModuleFormat::XVA: return PEARE_CONTAINER_XVA;
    case peare::ModuleFormat::SWAP: return PEARE_CONTAINER_SWAP;
    case peare::ModuleFormat::LVM: return PEARE_CONTAINER_LVM;
    case peare::ModuleFormat::EXT: return PEARE_CONTAINER_EXT;
    case peare::ModuleFormat::NTFS: return PEARE_CONTAINER_NTFS;
    case peare::ModuleFormat::XFS: return PEARE_CONTAINER_XFS;
    case peare::ModuleFormat::JFS: return PEARE_CONTAINER_JFS;
    case peare::ModuleFormat::JFS2: return PEARE_CONTAINER_JFS2;
    case peare::ModuleFormat::HPFS: return PEARE_CONTAINER_HPFS;
    case peare::ModuleFormat::SQUASHFS: return PEARE_CONTAINER_SQUASHFS;
    case peare::ModuleFormat::CRAMFS: return PEARE_CONTAINER_CRAMFS;
    case peare::ModuleFormat::HFSPLUS: return PEARE_CONTAINER_HFSPLUS;
    case peare::ModuleFormat::DMG: return PEARE_CONTAINER_DMG;
    case peare::ModuleFormat::BTRFS: return PEARE_CONTAINER_BTRFS;
    case peare::ModuleFormat::REGISTRY: return PEARE_CONTAINER_REGISTRY;
    case peare::ModuleFormat::BOOTCONFIG: return PEARE_CONTAINER_BOOTCONFIG;
    case peare::ModuleFormat::CAB: return PEARE_CONTAINER_CAB;
    case peare::ModuleFormat::RAW_DISK: return PEARE_CONTAINER_RAW_DISK;
    case peare::ModuleFormat::ANDROID_SPARSE: return PEARE_CONTAINER_ANDROID_SPARSE;
    case peare::ModuleFormat::ANDROID_SUPER: return PEARE_CONTAINER_ANDROID_SUPER;
    case peare::ModuleFormat::XNB: return PEARE_CONTAINER_XNB;
    case peare::ModuleFormat::DXBC: return PEARE_CONTAINER_DXBC;
    case peare::ModuleFormat::NUP: return PEARE_CONTAINER_NUP;
    case peare::ModuleFormat::XDBF: return PEARE_CONTAINER_XDBF;
    case peare::ModuleFormat::ANDROID_APK: return PEARE_CONTAINER_ANDROID_APK;
    case peare::ModuleFormat::ZIP: return PEARE_CONTAINER_ZIP;
    case peare::ModuleFormat::TAR: return PEARE_CONTAINER_TAR;
    case peare::ModuleFormat::ASAR: return PEARE_CONTAINER_ASAR;
    case peare::ModuleFormat::LINUX_RAID: return PEARE_CONTAINER_LINUX_RAID;
    case peare::ModuleFormat::DYNAMIC_DISK: return PEARE_CONTAINER_DYNAMIC_DISK;
    case peare::ModuleFormat::WINCE_ROM: return PEARE_CONTAINER_WINCE_ROM;
    case peare::ModuleFormat::FFU: return PEARE_CONTAINER_FFU;
    case peare::ModuleFormat::OS2_EA: return PEARE_CONTAINER_OS2_EA;
    case peare::ModuleFormat::RESX: return PEARE_CONTAINER_RESX;
    case peare::ModuleFormat::DOTNET_RESOURCES: return PEARE_CONTAINER_DOTNET_RESOURCES;
    case peare::ModuleFormat::CUE_BIN: return PEARE_CONTAINER_CUE_BIN;
    case peare::ModuleFormat::FLOPPY_IMAGE: return PEARE_CONTAINER_FLOPPY_IMAGE;
    case peare::ModuleFormat::PS3_PUP: return PEARE_CONTAINER_PS3_PUP;
    case peare::ModuleFormat::WAD: return PEARE_CONTAINER_WAD;
    case peare::ModuleFormat::MTF: return PEARE_CONTAINER_MTF;
    case peare::ModuleFormat::MDF_MDS: return PEARE_CONTAINER_MDF_MDS;
    case peare::ModuleFormat::PARALLELS_HDD: return PEARE_CONTAINER_PARALLELS_HDD;
    case peare::ModuleFormat::PS2_ROMDIR: return PEARE_CONTAINER_PS2_ROMDIR;
    case peare::ModuleFormat::MSI: return PEARE_CONTAINER_MSI;
    case peare::ModuleFormat::MSG: return PEARE_CONTAINER_MSG;
    case peare::ModuleFormat::MAC_RESOURCE_FORK: return PEARE_CONTAINER_RESOURCE_FORK;
    case peare::ModuleFormat::APPLE_SINGLE: return PEARE_CONTAINER_APPLE_SINGLE;
    case peare::ModuleFormat::APPLE_DOUBLE: return PEARE_CONTAINER_APPLE_DOUBLE;
    case peare::ModuleFormat::MAC_BINARY: return PEARE_CONTAINER_MAC_BINARY;
    case peare::ModuleFormat::BINHEX: return PEARE_CONTAINER_BINHEX;
    case peare::ModuleFormat::QUAKE_PAK: return PEARE_CONTAINER_QUAKE_PAK;
    case peare::ModuleFormat::NARC: return PEARE_CONTAINER_NARC;
    case peare::ModuleFormat::TIA_PROJECT: return PEARE_CONTAINER_TIA_PROJECT;
    case peare::ModuleFormat::WINCC_PROJECT: return PEARE_CONTAINER_WINCC_PROJECT;
    case peare::ModuleFormat::WPI: return PEARE_CONTAINER_WPI;
    case peare::ModuleFormat::APPX: return PEARE_CONTAINER_APPX;
    case peare::ModuleFormat::MSIX: return PEARE_CONTAINER_MSIX;
    case peare::ModuleFormat::APPXBUNDLE: return PEARE_CONTAINER_APPXBUNDLE;
    case peare::ModuleFormat::EAPPX: return PEARE_CONTAINER_EAPPX;
    case peare::ModuleFormat::EMSIX: return PEARE_CONTAINER_EMSIX;
    case peare::ModuleFormat::EAPPXBUNDLE: return PEARE_CONTAINER_EAPPXBUNDLE;
    case peare::ModuleFormat::EMSIXBUNDLE: return PEARE_CONTAINER_EMSIXBUNDLE;
    case peare::ModuleFormat::XAP: return PEARE_CONTAINER_XAP;
    case peare::ModuleFormat::Unknown: return PEARE_CONTAINER_UNKNOWN;
    }
    return PEARE_CONTAINER_UNKNOWN;
}
peare_platform toCPlatform(peare::ResourcePlatform p) {
 switch(p){case peare::ResourcePlatform::Windows:return PEARE_PLATFORM_WINDOWS;case peare::ResourcePlatform::Os2:return PEARE_PLATFORM_OS2;case peare::ResourcePlatform::Other:return PEARE_PLATFORM_OTHER;default:return PEARE_PLATFORM_UNKNOWN;}}
void clearContext(peare_resource_context* c){if(c)std::memset(c,0,sizeof(*c));}


void freeSnapshotItem(peare_resource_snapshot_item* item)
{
    if (!item) return;
    std::free(item->payload.bytes);
    item->payload = {};
    std::free(item->context.source_name_utf8.bytes);
    std::free(item->context.type_utf8.bytes);
    std::free(item->context.identifier_utf8.bytes);
    std::free(item->context.language_utf8.bytes);
    std::free(item->archive_path_utf8.bytes);
    item->archive_path_utf8 = {};
    delete static_cast<peare::fs::ByteStorePtr*>(item->lazy_content);
    item->lazy_content = nullptr;
    std::free(item->sub_path);
    item->sub_path = nullptr;
    item->is_directory = 0;
    item->context = {};
}

peare_status fillSnapshotItem(const peare::OpenedResource& opened,
                              peare_resource_snapshot_item* item)
{
    if (!item || !opened.isValid()) return PEARE_STATUS_INVALID_ARGUMENT;
    *item = {};
    peare_status status = copyByteArray(opened.payload, &item->payload);
    if (status != PEARE_STATUS_OK) return status;
    // Layer-backed content is not read here: keep only the store, so building
    // this item (and the whole sibling list) costs nothing in bytes. The content
    // is materialised on demand in peare_resource_get_payload.
    if (opened.contentStore) {
        item->lazy_content = new (std::nothrow) peare::fs::ByteStorePtr(opened.contentStore);
        if (!item->lazy_content) {
            freeSnapshotItem(item);
            return PEARE_STATUS_ALLOCATION_FAILED;
        }
    }
    item->is_directory = opened.isDirectory ? 1 : 0;
    if (opened.isDirectory) {
        const QByteArray sp = opened.subPath.toUtf8();
        item->sub_path = static_cast<char*>(std::malloc(static_cast<size_t>(sp.size()) + 1));
        if (!item->sub_path) {
            freeSnapshotItem(item);
            return PEARE_STATUS_ALLOCATION_FAILED;
        }
        std::memcpy(item->sub_path, sp.constData(), static_cast<size_t>(sp.size()));
        item->sub_path[sp.size()] = '\0';
    }
    const auto& source = opened.context;
    item->context.container_format = toCFormat(source.containerFormat);
    item->context.platform = toCPlatform(source.platform);
    item->context.codepage = source.codePage;
    item->context.data_offset = source.dataOffset;
    item->context.data_size = source.dataSize;
    item->context.base_id = source.baseId;
    item->context.resource_index = source.resourceIndex;
    item->context.is_container = source.isContainer ? 1 : 0;
    status = copyUtf8(source.sourceName, &item->context.source_name_utf8);
    if (status == PEARE_STATUS_OK) status = copyUtf8(source.type, &item->context.type_utf8);
    if (status == PEARE_STATUS_OK) status = copyUtf8(source.identifier, &item->context.identifier_utf8);
    if (status == PEARE_STATUS_OK) status = copyUtf8(source.language, &item->context.language_utf8);
    if (status == PEARE_STATUS_OK)
        status = copyUtf8(opened.archivePath, &item->archive_path_utf8);
    if (status != PEARE_STATUS_OK) freeSnapshotItem(item);
    return status;
}

void destroySnapshot(peare_resource_handle_s* handle)
{
    if (!handle) return;
    freeSnapshotItem(&handle->primary);
    for (size_t i = 0; i < handle->related_count; ++i)
        freeSnapshotItem(&handle->related[i]);
    std::free(handle->related);
    handle->related = nullptr;
    handle->related_count = 0;
    delete static_cast<peare::fs::ByteStorePtr*>(handle->source_guard);
    handle->source_guard = nullptr;
}

peare_status makeResourceHandle(const std::shared_ptr<SessionState>& state,
                                int resourceIndex,
                                peare_resource_handle* out_resource)
{
    if (!out_resource) return PEARE_STATUS_INVALID_ARGUMENT;
    *out_resource = nullptr;
    if (!state) return PEARE_STATUS_INVALID_HANDLE;
    if (state->sourceGuard && !state->sourceGuard->validate()) return PEARE_STATUS_INTEGRITY_FAILED;
    const peare::OpenedResource primary = state->session.openResource(resourceIndex);
    if (state->sourceGuard && !state->sourceGuard->validate()) return PEARE_STATUS_INTEGRITY_FAILED;
    if (!primary.isValid()) {
        const peare::ResourceEntry* entry = state->session.resourceEntry(resourceIndex);
        return entry && entry->deferredContent ? PEARE_STATUS_INTEGRITY_FAILED
                                               : PEARE_STATUS_NOT_FOUND;
    }

    auto* handle = new (std::nothrow) peare_resource_handle_s{};
    if (!handle) return PEARE_STATUS_ALLOCATION_FAILED;
    handle->magic = PEARE_RESOURCE_SNAPSHOT_MAGIC;
    handle->version = PEARE_RESOURCE_SNAPSHOT_VERSION;
    if (state->sourceGuard) {
        handle->source_guard = new (std::nothrow) peare::fs::ByteStorePtr(state->sourceGuard);
        if (!handle->source_guard) { delete handle; return PEARE_STATUS_ALLOCATION_FAILED; }
    }

    const peare_status status = fillSnapshotItem(primary, &handle->primary);
    if (status != PEARE_STATUS_OK) {
        destroySnapshot(handle); delete handle; return status;
    }
    // Do not build the unused related snapshot for each resource.
    *out_resource = handle;
    return PEARE_STATUS_OK;
}
}

extern "C" {
peare_status peare_opener_create(peare_opener_handle* out_opener)
{
    if (!out_opener)
        return PEARE_STATUS_INVALID_ARGUMENT;
    *out_opener = nullptr;
    try {
        auto* handle = new peare_opener_handle_s;
        handle->state = std::make_shared<SessionState>();
        *out_opener = handle;
        return PEARE_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return PEARE_STATUS_ALLOCATION_FAILED;
    } catch (...) {
        return PEARE_STATUS_INTERNAL_ERROR;
    }
}

void peare_opener_destroy(peare_opener_handle opener)
{
    if (opener) {
        opener->password.fill(QChar(0));
        opener->tibxPrivateKey.fill(0);
        opener->tibxKeyPassphrase.fill(QChar(0));
    }
    delete opener;
}

peare_status peare_opener_set_password(peare_opener_handle opener,
                                       const char* password_utf8)
{
    if (!opener || !opener->state) return PEARE_STATUS_INVALID_HANDLE;
    opener->password.fill(QChar(0));
    opener->password = password_utf8 ? QString::fromUtf8(password_utf8) : QString();
    return PEARE_STATUS_OK;
}

peare_status peare_opener_set_veeam_restore_point(peare_opener_handle opener, uint64_t number)
{
    if (!opener || !opener->state) return PEARE_STATUS_INVALID_HANDLE;
    opener->veeamRestorePoint = number;
    return PEARE_STATUS_OK;
}

peare_status peare_opener_set_tibx_private_key(peare_opener_handle opener,
                                               const uint8_t* bytes, size_t length)
{
    if (!opener || !opener->state) return PEARE_STATUS_INVALID_HANDLE;
    if ((!bytes && length) || length > static_cast<size_t>(std::numeric_limits<int>::max()))
        return PEARE_STATUS_INVALID_ARGUMENT;
    try {
        QByteArray next;
        if (length) next = QByteArray(reinterpret_cast<const char*>(bytes), static_cast<int>(length));
        opener->tibxPrivateKey.fill(0);
        opener->tibxPrivateKey = std::move(next);
        return PEARE_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return PEARE_STATUS_ALLOCATION_FAILED;
    } catch (...) {
        return PEARE_STATUS_INTERNAL_ERROR;
    }
}

peare_status peare_opener_set_tibx_key_passphrase(peare_opener_handle opener,
                                                 const char* passphrase_utf8)
{
    if (!opener || !opener->state) return PEARE_STATUS_INVALID_HANDLE;
    try {
        const QString next = passphrase_utf8 ? QString::fromUtf8(passphrase_utf8) : QString();
        opener->tibxKeyPassphrase.fill(QChar(0));
        opener->tibxKeyPassphrase = next;
        return PEARE_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return PEARE_STATUS_ALLOCATION_FAILED;
    } catch (...) {
        return PEARE_STATUS_INTERNAL_ERROR;
    }
}

// ---- Unified open --------------------------------------------------------

peare_status peare_source_create_callback(uint64_t length, const char* name_utf8,
                                          void* context, peare_source_read_callback read,
                                          peare_source_release_callback release,
                                          peare_source_handle* out_source)
{
    if (!out_source) return PEARE_STATUS_INVALID_ARGUMENT;
    *out_source = nullptr;
    if (!read) return PEARE_STATUS_INVALID_ARGUMENT;
    if (length > static_cast<uint64_t>(INT64_MAX)) return PEARE_STATUS_OUT_OF_RANGE;
    try {
        std::unique_ptr<peare_source_handle_s> source(new peare_source_handle_s{});
        std::shared_ptr<CallbackStore> store = std::make_shared<CallbackStore>(
            static_cast<std::int64_t>(length), context, read, release);
        source->name = name_utf8 ? QString::fromUtf8(name_utf8) : QStringLiteral("source.bin");
        source->store = store;
        source->sourceGuard = store;
        store->takeOwnership();
        *out_source = source.release();
        return PEARE_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return PEARE_STATUS_ALLOCATION_FAILED;
    } catch (...) {
        return PEARE_STATUS_INTERNAL_ERROR;
    }
}

// Internal only: building a file source is not part of the public ABI (external
// callers open files by path via peare_opener_open_file). Kept as a helper for
// that shim.
static peare_status makeFileSource(const char* path_utf8, peare_source_handle* out_source)
{
    if (!out_source) return PEARE_STATUS_INVALID_ARGUMENT;
    *out_source = nullptr;
    if (!path_utf8) return PEARE_STATUS_INVALID_ARGUMENT;
    auto* s = new (std::nothrow) peare_source_handle_s{};
    if (!s) return PEARE_STATUS_ALLOCATION_FAILED;
    s->isFile = true;
    s->filePath = QString::fromUtf8(path_utf8);
    s->name = s->filePath;
    *out_source = s;
    return PEARE_STATUS_OK;
}

peare_status peare_resource_get_source(peare_resource_handle resource, peare_source_handle* out_source)
{
    if (!out_source) return PEARE_STATUS_INVALID_ARGUMENT;
    *out_source = nullptr;
    if (!peare_resource_snapshot_valid(resource)) return PEARE_STATUS_INVALID_HANDLE;
    if (!guardValid(resource->source_guard)) return PEARE_STATUS_INTEGRITY_FAILED;
    auto* s = new (std::nothrow) peare_source_handle_s{};
    if (!s) return PEARE_STATUS_ALLOCATION_FAILED;
    if (resource->source_guard)
        s->sourceGuard = *static_cast<peare::fs::ByteStorePtr*>(resource->source_guard);
    const peare_resource_snapshot_item& it = resource->primary;
    // Prefer the lazy store (no materialisation here); fall back to the array.
    if (it.lazy_content) {
        auto* store = static_cast<peare::fs::ByteStorePtr*>(it.lazy_content);
        if (store) s->store = *store;
    }
    // Directory container: reopen the fs image (in the store) at its subpath.
    if (it.is_directory && it.sub_path)
        s->subPath = QString::fromUtf8(it.sub_path);
    if (!s->store && !it.is_directory)
        s->bytes = QByteArray(reinterpret_cast<const char*>(it.payload.bytes),
                              static_cast<int>(it.payload.length));
    s->name = it.context.identifier_utf8.bytes
        ? QString::fromUtf8(reinterpret_cast<const char*>(it.context.identifier_utf8.bytes),
                            static_cast<int>(it.context.identifier_utf8.length))
        : QStringLiteral("resource.bin");
    *out_source = s;
    return PEARE_STATUS_OK;
}

peare_status peare_opener_open(peare_opener_handle opener, peare_source_handle source)
{
    if (!opener || !opener->state) return PEARE_STATUS_INVALID_HANDLE;
    if (!source) return PEARE_STATUS_INVALID_ARGUMENT;
    if (source->sourceGuard && !source->sourceGuard->validate())
        return PEARE_STATUS_INTEGRITY_FAILED;
    if (source->store && !source->store->validate())
        return PEARE_STATUS_INTEGRITY_FAILED;
    try {
        auto next = std::make_shared<SessionState>();
        next->sourceGuard = source->sourceGuard;
        bool opened = false;
        if (source->isFile) {
            opened = next->session.openFile(source->filePath, opener->password, opener->tibxPrivateKey,
                                            opener->tibxKeyPassphrase);
        } else if (source->store) {
            // Open the positioned source without copying the full nested image.
            // A subPath selects one directory for lazy file-system enumeration.
            opened = next->session.openStore(source->store, source->name, source->subPath,
                                             opener->password, opener->tibxPrivateKey, opener->tibxKeyPassphrase);
        } else {
            opened = next->session.openBuffer(source->bytes, source->name, opener->password,
                                              opener->tibxPrivateKey, opener->tibxKeyPassphrase);
        }
        opener->state = std::move(next);
        QStringList paths = opener->state->session.sourceFiles();
        if (source->isFile) paths.prepend(source->filePath);
        opener->state->sourceGuard = std::make_shared<PhysicalSourceGuard>(opener->state->sourceGuard, paths);
        if (source->sourceGuard && !source->sourceGuard->validate())
            return PEARE_STATUS_INTEGRITY_FAILED;
        if (opened) return PEARE_STATUS_OK;
        switch (opener->state->session.info().openError) {
        case peare::ModuleOpenError::PasswordRequired:
            return PEARE_STATUS_PASSWORD_REQUIRED;
        case peare::ModuleOpenError::PasswordInvalidOrCorrupt:
            return PEARE_STATUS_PASSWORD_INVALID;
        case peare::ModuleOpenError::PrivateKeyRequired:
            return PEARE_STATUS_PRIVATE_KEY_REQUIRED;
        case peare::ModuleOpenError::PrivateKeyInvalidOrCorrupt:
            return PEARE_STATUS_PRIVATE_KEY_INVALID;
        case peare::ModuleOpenError::PasswordOrPrivateKeyRequired:
            return PEARE_STATUS_PASSWORD_OR_PRIVATE_KEY_REQUIRED;
        case peare::ModuleOpenError::PrivateKeyPassphraseRequired:
            return PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_REQUIRED;
        case peare::ModuleOpenError::PrivateKeyPassphraseInvalid:
            return PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_INVALID;
        case peare::ModuleOpenError::PrivateKeyKdfLimitExceeded:
            return PEARE_STATUS_PRIVATE_KEY_KDF_LIMIT_EXCEEDED;
        case peare::ModuleOpenError::None:
            return PEARE_STATUS_OPEN_FAILED;
        }
        return PEARE_STATUS_OPEN_FAILED;
    } catch (...) {
        if (source->sourceGuard && !source->sourceGuard->validate())
            return PEARE_STATUS_INTEGRITY_FAILED;
        return PEARE_STATUS_INTERNAL_ERROR;
    }
}

peare_status peare_opener_open_parts(peare_opener_handle opener,
                                     const peare_source_handle* parts, size_t part_count)
{
    if (!opener || !opener->state) return PEARE_STATUS_INVALID_HANDLE;
    if (!parts || !part_count) return PEARE_STATUS_INVALID_ARGUMENT;
    if (part_count == 1) return opener->veeamRestorePoint ? PEARE_STATUS_INVALID_ARGUMENT : peare_opener_open(opener, parts[0]);
    peare::fs::ByteStorePtr guard;
    try {
        std::vector<std::pair<peare::fs::ByteStorePtr, QString> > sources;
        std::vector<peare::fs::ByteStorePtr> guards;
        for (size_t i = 0; i < part_count; ++i) {
            const peare_source_handle source = parts[i];
            if (!source || !source->subPath.isEmpty()) return PEARE_STATUS_INVALID_ARGUMENT;
            if (source->sourceGuard && !source->sourceGuard->validate()) return PEARE_STATUS_INTEGRITY_FAILED;
            peare::fs::ByteStorePtr store = source->store;
            if (!store && source->isFile) store = std::make_shared<peare::fs::QFileByteStore>(source->filePath);
            if (!store) {
                std::vector<std::uint8_t> bytes;
                if (!source->bytes.isEmpty()) {
                    const auto* begin = reinterpret_cast<const std::uint8_t*>(source->bytes.constData());
                    bytes.assign(begin, begin + source->bytes.size());
                }
                store = std::make_shared<peare::fs::MemoryStore>(std::move(bytes));
            }
            if (!store->validate()) return PEARE_STATUS_INTEGRITY_FAILED;
            sources.push_back(std::make_pair(store, source->name));
            guards.push_back(store);
            if (source->sourceGuard) guards.push_back(source->sourceGuard);
        }
        guard = std::make_shared<SourceSetGuard>(std::move(guards));
        auto next = std::make_shared<SessionState>();
        next->sourceGuard = guard;
        const bool opened = next->session.openParts(sources, opener->password, opener->tibxPrivateKey,
                                                    opener->tibxKeyPassphrase, opener->veeamRestorePoint);
        QStringList paths = next->session.sourceFiles();
        for (size_t i = 0; i < part_count; ++i) {
            if (parts[i]->isFile) paths.append(parts[i]->filePath);
            paths.append(sourceFiles(parts[i]->sourceGuard));
        }
        next->sourceGuard = std::make_shared<PhysicalSourceGuard>(guard, paths);
        opener->state = std::move(next);
        if (!guard->validate()) return PEARE_STATUS_INTEGRITY_FAILED;
        if (opened) return PEARE_STATUS_OK;
        switch (opener->state->session.info().openError) {
        case peare::ModuleOpenError::PasswordRequired: return PEARE_STATUS_PASSWORD_REQUIRED;
        case peare::ModuleOpenError::PasswordInvalidOrCorrupt: return PEARE_STATUS_PASSWORD_INVALID;
        case peare::ModuleOpenError::PrivateKeyRequired: return PEARE_STATUS_PRIVATE_KEY_REQUIRED;
        case peare::ModuleOpenError::PrivateKeyInvalidOrCorrupt: return PEARE_STATUS_PRIVATE_KEY_INVALID;
        case peare::ModuleOpenError::PasswordOrPrivateKeyRequired: return PEARE_STATUS_PASSWORD_OR_PRIVATE_KEY_REQUIRED;
        case peare::ModuleOpenError::PrivateKeyPassphraseRequired: return PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_REQUIRED;
        case peare::ModuleOpenError::PrivateKeyPassphraseInvalid: return PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_INVALID;
        case peare::ModuleOpenError::PrivateKeyKdfLimitExceeded: return PEARE_STATUS_PRIVATE_KEY_KDF_LIMIT_EXCEEDED;
        case peare::ModuleOpenError::None: return PEARE_STATUS_OPEN_FAILED;
        }
        return PEARE_STATUS_OPEN_FAILED;
    } catch (const std::bad_alloc&) {
        return guard && !guard->validate() ? PEARE_STATUS_INTEGRITY_FAILED : PEARE_STATUS_ALLOCATION_FAILED;
    } catch (...) {
        return guard && !guard->validate() ? PEARE_STATUS_INTEGRITY_FAILED : PEARE_STATUS_INTERNAL_ERROR;
    }
}

void peare_source_destroy(peare_source_handle source)
{
    delete source;
}

// ---- Convenience shims over the unified path -----------------------------

peare_status peare_opener_probe_directory(const char* path_utf8, peare_container_format* out_format)
{
    if (!path_utf8 || !out_format) return PEARE_STATUS_INVALID_ARGUMENT;
    *out_format = PEARE_CONTAINER_UNKNOWN;
    try {
        const QString path = QString::fromUtf8(path_utf8);
        if (!QFileInfo(path).isDir()) return PEARE_STATUS_OPEN_FAILED;
        if (peare::fs::isSparseBundle(path)) *out_format = PEARE_CONTAINER_SPARSEBUNDLE;
        return PEARE_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return PEARE_STATUS_ALLOCATION_FAILED;
    } catch (...) {
        return PEARE_STATUS_INTERNAL_ERROR;
    }
}

peare_status peare_opener_open_file(peare_opener_handle opener, const char* path_utf8)
{
    peare_source_handle src = nullptr;
    peare_status st = makeFileSource(path_utf8, &src);
    if (st != PEARE_STATUS_OK) return st;
    st = peare_opener_open(opener, src);
    peare_source_destroy(src);
    return st;
}

peare_status peare_opener_close(peare_opener_handle opener)
{
    if (!opener || !opener->state)
        return PEARE_STATUS_INVALID_HANDLE;
    try {
        opener->password.fill(QChar(0));
        opener->password = QString();
        opener->tibxPrivateKey.fill(0);
        opener->tibxPrivateKey.clear();
        opener->tibxKeyPassphrase.fill(QChar(0));
        opener->tibxKeyPassphrase = QString();
        opener->state = std::make_shared<SessionState>();
        return PEARE_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return PEARE_STATUS_ALLOCATION_FAILED;
    } catch (...) {
        return PEARE_STATUS_INTERNAL_ERROR;
    }
}

peare_status peare_opener_get_container_format(peare_opener_handle opener,
                                                peare_container_format* out_format)
{
    if (!out_format)
        return PEARE_STATUS_INVALID_ARGUMENT;
    *out_format = PEARE_CONTAINER_UNKNOWN;
    if (!opener || !opener->state)
        return PEARE_STATUS_INVALID_HANDLE;
    if (!opener->state->session.isOpen())
        return PEARE_STATUS_NOT_FOUND;
    *out_format = toCFormat(opener->state->session.info().format);
    return PEARE_STATUS_OK;
}

peare_status peare_opener_get_source_file_count(peare_opener_handle opener, size_t* out_count)
{
    if (!out_count) return PEARE_STATUS_INVALID_ARGUMENT;
    *out_count = 0;
    if (!opener || !opener->state) return PEARE_STATUS_INVALID_HANDLE;
    if (!opener->state->session.isOpen()) return PEARE_STATUS_NOT_OPEN;
    try {
        *out_count = size_t(sourceFiles(opener->state->sourceGuard).size());
        return PEARE_STATUS_OK;
    } catch (const std::bad_alloc&) { return PEARE_STATUS_ALLOCATION_FAILED; }
      catch (...) { return PEARE_STATUS_INTERNAL_ERROR; }
}

peare_status peare_opener_get_source_file_path(peare_opener_handle opener, size_t index, peare_blob* out_path_utf8)
{
    if (!out_path_utf8) return PEARE_STATUS_INVALID_ARGUMENT;
    out_path_utf8->bytes = nullptr;
    out_path_utf8->length = 0;
    if (!opener || !opener->state) return PEARE_STATUS_INVALID_HANDLE;
    if (!opener->state->session.isOpen()) return PEARE_STATUS_NOT_OPEN;
    try {
        const auto paths = sourceFiles(opener->state->sourceGuard);
        if (index >= size_t(paths.size())) return PEARE_STATUS_OUT_OF_RANGE;
        return copyUtf8(paths.at(int(index)), out_path_utf8);
    } catch (const std::bad_alloc&) { return PEARE_STATUS_ALLOCATION_FAILED; }
      catch (...) { return PEARE_STATUS_INTERNAL_ERROR; }
}

peare_status peare_opener_get_description(peare_opener_handle opener,
                                             peare_blob* out_description_utf8)
{
    if (!out_description_utf8)
        return PEARE_STATUS_INVALID_ARGUMENT;
    out_description_utf8->bytes = nullptr;
    out_description_utf8->length = 0;
    if (!opener || !opener->state)
        return PEARE_STATUS_INVALID_HANDLE;
    if (!opener->state->session.isOpen())
        return PEARE_STATUS_NOT_OPEN;
    return copyUtf8(opener->state->session.info().description, out_description_utf8);
}

peare_status peare_opener_get_folder_count(peare_opener_handle opener, size_t* out_count)
{
    if (!out_count)
        return PEARE_STATUS_INVALID_ARGUMENT;
    *out_count = 0;
    if (!opener || !opener->state)
        return PEARE_STATUS_INVALID_HANDLE;
    if (!opener->state->session.isOpen())
        return PEARE_STATUS_NOT_OPEN;
    *out_count = static_cast<size_t>(opener->state->session.folders().size());
    return PEARE_STATUS_OK;
}

peare_status peare_opener_get_folder_type(peare_opener_handle opener,
                                          size_t folder_index,
                                          peare_blob* out_type_utf8)
{
    if (!out_type_utf8)
        return PEARE_STATUS_INVALID_ARGUMENT;
    out_type_utf8->bytes = nullptr;
    out_type_utf8->length = 0;
    if (!opener || !opener->state)
        return PEARE_STATUS_INVALID_HANDLE;
    const auto& folders = opener->state->session.folders();
    if (folder_index >= static_cast<size_t>(folders.size()))
        return PEARE_STATUS_OUT_OF_RANGE;
    return copyUtf8(folders.at(static_cast<int>(folder_index)).type, out_type_utf8);
}

peare_status peare_opener_get_resource_count(peare_opener_handle opener,
                                             size_t folder_index,
                                             size_t* out_count)
{
    if (!out_count)
        return PEARE_STATUS_INVALID_ARGUMENT;
    *out_count = 0;
    if (!opener || !opener->state)
        return PEARE_STATUS_INVALID_HANDLE;
    const auto& folders = opener->state->session.folders();
    if (folder_index >= static_cast<size_t>(folders.size()))
        return PEARE_STATUS_OUT_OF_RANGE;
    *out_count = static_cast<size_t>(folders.at(static_cast<int>(folder_index)).resourceIndices.size());
    return PEARE_STATUS_OK;
}

peare_status peare_opener_open_resource_at(peare_opener_handle opener,
                                           size_t folder_index,
                                           size_t resource_index,
                                           peare_resource_handle* out_resource)
{
    if (!out_resource)
        return PEARE_STATUS_INVALID_ARGUMENT;
    *out_resource = nullptr;
    if (!opener || !opener->state)
        return PEARE_STATUS_INVALID_HANDLE;

    const auto& folders = opener->state->session.folders();
    if (folder_index >= static_cast<size_t>(folders.size()))
        return PEARE_STATUS_OUT_OF_RANGE;
    const auto& indices = folders.at(static_cast<int>(folder_index)).resourceIndices;
    if (resource_index >= static_cast<size_t>(indices.size()))
        return PEARE_STATUS_OUT_OF_RANGE;

    try {
        return makeResourceHandle(opener->state, indices.at(static_cast<int>(resource_index)), out_resource);
    } catch (const std::bad_alloc&) {
        return PEARE_STATUS_ALLOCATION_FAILED;
    } catch (...) {
        return PEARE_STATUS_INTERNAL_ERROR;
    }
}

peare_status peare_opener_find_resource(peare_opener_handle opener,
                                        const char* type_utf8,
                                        const char* identifier_utf8,
                                        const char* preferred_language_utf8,
                                        peare_resource_handle* out_resource)
{
    if (!out_resource || !type_utf8 || !identifier_utf8)
        return PEARE_STATUS_INVALID_ARGUMENT;
    *out_resource = nullptr;
    if (!opener || !opener->state)
        return PEARE_STATUS_INVALID_HANDLE;

    try {
        const int index = opener->state->session.findResource(
            QString::fromUtf8(type_utf8),
            QString::fromUtf8(identifier_utf8),
            preferred_language_utf8 ? QString::fromUtf8(preferred_language_utf8) : QString());
        if (index < 0)
            return PEARE_STATUS_NOT_FOUND;
        return makeResourceHandle(opener->state, index, out_resource);
    } catch (const std::bad_alloc&) {
        return PEARE_STATUS_ALLOCATION_FAILED;
    } catch (...) {
        return PEARE_STATUS_INTERNAL_ERROR;
    }
}

void peare_resource_destroy(peare_resource_handle resource)
{
    if (!peare_resource_snapshot_valid(resource)) return;
    destroySnapshot(resource);
    resource->magic = 0;
    delete resource;
}

peare_status peare_resource_get_payload(peare_resource_handle resource, peare_blob* out_payload)
{
    if (!out_payload) return PEARE_STATUS_INVALID_ARGUMENT;
    out_payload->bytes = nullptr; out_payload->length = 0;
    if (!peare_resource_snapshot_valid(resource)) return PEARE_STATUS_INVALID_HANDLE;
    if (!guardValid(resource->source_guard)) return PEARE_STATUS_INTEGRITY_FAILED;
    // Directory containers have no file payload; their store is the full image.
    // Open the directory as a container instead of materializing the image.
    if (resource->primary.is_directory) return PEARE_STATUS_OK;
    // Materialize one layer-backed file only when the caller requests its bytes.
    if (resource->primary.lazy_content) {
        auto* store = static_cast<peare::fs::ByteStorePtr*>(resource->primary.lazy_content);
        if (store && *store) {
            const peare_status status = copyStore(**store, out_payload);
            if (!guardValid(resource->source_guard)) {
                std::free(out_payload->bytes);
                out_payload->bytes = nullptr;
                out_payload->length = 0;
                return PEARE_STATUS_INTEGRITY_FAILED;
            }
            return status;
        }
    }
    return copyBytes(reinterpret_cast<const char*>(resource->primary.payload.bytes),
                     resource->primary.payload.length, out_payload);
}

peare_status peare_resource_read(peare_resource_handle resource, std::uint64_t offset,
                                 std::uint8_t* buffer, std::size_t capacity,
                                 std::size_t* out_read)
{
    if (!out_read || (capacity && !buffer)) return PEARE_STATUS_INVALID_ARGUMENT;
    *out_read = 0;
    if (!peare_resource_snapshot_valid(resource)) return PEARE_STATUS_INVALID_HANDLE;
    if (!guardValid(resource->source_guard)) return PEARE_STATUS_INTEGRITY_FAILED;
    if (resource->primary.is_directory) return PEARE_STATUS_NOT_APPLICABLE;
    const std::size_t amount = std::min<std::size_t>(capacity, INT_MAX);
    if (resource->primary.lazy_content) {
        auto* store = static_cast<peare::fs::ByteStorePtr*>(resource->primary.lazy_content);
        if (!store || !*store) return PEARE_STATUS_INTERNAL_ERROR;
        const std::int64_t size = (*store)->capacity();
        if (size < 0) return PEARE_STATUS_DECODE_FAILED;
        if (offset > std::uint64_t(size)) return PEARE_STATUS_OUT_OF_RANGE;
        if (offset == std::uint64_t(size)) return PEARE_STATUS_OK;
        if (!amount) return PEARE_STATUS_OK;
        const int read = (*store)->read(std::int64_t(offset), buffer, int(amount));
        if (!guardValid(resource->source_guard)) return PEARE_STATUS_INTEGRITY_FAILED;
        if (read < 0) return PEARE_STATUS_DECODE_FAILED;
        if (!read) return PEARE_STATUS_INTEGRITY_FAILED;
        *out_read = std::size_t(read);
        return PEARE_STATUS_OK;
    }
    const std::size_t size = resource->primary.payload.length;
    if (offset > size) return PEARE_STATUS_OUT_OF_RANGE;
    if (offset == size) return PEARE_STATUS_OK;
    if (!amount) return PEARE_STATUS_OK;
    const std::size_t read = std::min(amount, size - std::size_t(offset));
    std::memcpy(buffer, resource->primary.payload.bytes + std::size_t(offset), read);
    *out_read = read;
    return PEARE_STATUS_OK;
}

peare_status peare_resource_read_original(peare_resource_handle resource, std::uint64_t offset,
                                          std::uint8_t* buffer, std::size_t capacity,
                                          std::size_t* out_read)
{
    if (!out_read || (capacity && !buffer)) return PEARE_STATUS_INVALID_ARGUMENT;
    *out_read = 0;
    if (!peare_resource_snapshot_valid(resource)) return PEARE_STATUS_INVALID_HANDLE;
    if (!guardValid(resource->source_guard)) return PEARE_STATUS_INTEGRITY_FAILED;
    if (resource->primary.is_directory) return PEARE_STATUS_NOT_APPLICABLE;
    const auto* stored = static_cast<peare::fs::ByteStorePtr*>(resource->primary.lazy_content);
    const auto restored = stored ? std::dynamic_pointer_cast<peare::fs::AcronisRestoredStore>(*stored)
                                 : std::shared_ptr<peare::fs::AcronisRestoredStore>();
    if (!restored) return peare_resource_read(resource, offset, buffer, capacity, out_read);
    const auto& original = restored->original();
    const std::int64_t size = original->capacity();
    if (size < 0) return PEARE_STATUS_DECODE_FAILED;
    if (offset > std::uint64_t(size)) return PEARE_STATUS_OUT_OF_RANGE;
    if (offset == std::uint64_t(size) || !capacity) return PEARE_STATUS_OK;
    const int amount = static_cast<int>(std::min<std::size_t>(capacity, INT_MAX));
    const int read = original->read(static_cast<std::int64_t>(offset), buffer, amount);
    if (!guardValid(resource->source_guard)) return PEARE_STATUS_INTEGRITY_FAILED;
    if (read < 0) return PEARE_STATUS_DECODE_FAILED;
    if (!read) return PEARE_STATUS_INTEGRITY_FAILED;
    *out_read = static_cast<std::size_t>(read);
    return PEARE_STATUS_OK;
}

peare_status peare_resource_get_converted_extensions(peare_resource_handle resource, peare_blob_array* out_extensions_utf8)
{
    if (!out_extensions_utf8) return PEARE_STATUS_INVALID_ARGUMENT;
    out_extensions_utf8->items = nullptr; out_extensions_utf8->count = 0;
    if (!peare_resource_snapshot_valid(resource)) return PEARE_STATUS_INVALID_HANDLE;
    const auto& context = resource->primary.context;
    const QString type = QString::fromUtf8(reinterpret_cast<const char*>(context.type_utf8.bytes), int(context.type_utf8.length));
    if (type != QStringLiteral("PE_MODULE")) return PEARE_STATUS_NOT_APPLICABLE;
    auto* items = static_cast<peare_blob*>(std::calloc(1, sizeof(peare_blob)));
    if (!items) return PEARE_STATUS_ALLOCATION_FAILED;
    const peare_status status = copyBytes(".dll", 4, &items[0]);
    if (status != PEARE_STATUS_OK) { std::free(items); return status; }
    out_extensions_utf8->items = items; out_extensions_utf8->count = 1;
    return PEARE_STATUS_OK;
}

peare_status peare_resource_convert(peare_resource_handle resource, const char* extension_utf8, peare_blob_array* out_files)
{
    if (!out_files || !extension_utf8) return PEARE_STATUS_INVALID_ARGUMENT;
    out_files->items = nullptr; out_files->count = 0;
    if (!peare_resource_snapshot_valid(resource)) return PEARE_STATUS_INVALID_HANDLE;
    const auto& context = resource->primary.context;
    const QString type = QString::fromUtf8(reinterpret_cast<const char*>(context.type_utf8.bytes), int(context.type_utf8.length));
    QString extension = QString::fromUtf8(extension_utf8).trimmed().toLower();
    const QByteArray source(reinterpret_cast<const char*>(resource->primary.payload.bytes), int(resource->primary.payload.length));
    if (type != QStringLiteral("PE_MODULE")) return PEARE_STATUS_NOT_APPLICABLE;
    if (extension != QStringLiteral(".dll") && extension != QStringLiteral(".exe")) return PEARE_STATUS_NOT_APPLICABLE;
    const peare::PeImageLayoutResult layout = peare::PeImageExport::classify(source);
    QByteArray converted;
    if (layout.kind == peare::PeImageLayoutKind::File ||
        layout.kind == peare::PeImageLayoutKind::Hybrid) {
        // A PE that is already a valid file image must be preserved.  Rebuilding it
        // as though RVAs were byte offsets corrupts the output or can fail silently.
        converted = source;
    } else if (layout.kind == peare::PeImageLayoutKind::LoadedImage) {
        QString error;
        converted = peare::PeImageExport::rebuildFileImage(source, &error);
    } else {
        return PEARE_STATUS_DECODE_FAILED;
    }
    if (converted.isEmpty()) return PEARE_STATUS_DECODE_FAILED;
    auto* items = static_cast<peare_blob*>(std::calloc(1, sizeof(peare_blob)));
    if (!items) return PEARE_STATUS_ALLOCATION_FAILED;
    const peare_status status = copyByteArray(converted, &items[0]);
    if (status != PEARE_STATUS_OK) { std::free(items); return status; }
    out_files->items = items; out_files->count = 1;
    return PEARE_STATUS_OK;
}

void peare_resource_conversion_array_free(peare_blob_array* array)
{
    if (!array) return;
    for (size_t i=0;i<array->count;++i) { std::free(array->items[i].bytes); array->items[i] = {}; }
    std::free(array->items); array->items=nullptr; array->count=0;
}

peare_status peare_resource_get_context(peare_resource_handle resource,
                                        peare_resource_context* out_context)
{
    if (!out_context) return PEARE_STATUS_INVALID_ARGUMENT;
    clearContext(out_context);
    if (!peare_resource_snapshot_valid(resource)) return PEARE_STATUS_INVALID_HANDLE;
    const peare_resource_context& source = resource->primary.context;
    out_context->container_format = source.container_format;
    out_context->platform = source.platform;
    out_context->codepage = source.codepage;
    out_context->data_offset = source.data_offset;
    out_context->data_size = source.data_size;
    out_context->base_id = source.base_id;
    out_context->resource_index = source.resource_index;
    out_context->is_container = source.is_container;
    peare_status status = copyBytes(reinterpret_cast<const char*>(source.source_name_utf8.bytes), source.source_name_utf8.length, &out_context->source_name_utf8);
    if (status == PEARE_STATUS_OK) status = copyBytes(reinterpret_cast<const char*>(source.type_utf8.bytes), source.type_utf8.length, &out_context->type_utf8);
    if (status == PEARE_STATUS_OK) status = copyBytes(reinterpret_cast<const char*>(source.identifier_utf8.bytes), source.identifier_utf8.length, &out_context->identifier_utf8);
    if (status == PEARE_STATUS_OK) status = copyBytes(reinterpret_cast<const char*>(source.language_utf8.bytes), source.language_utf8.length, &out_context->language_utf8);
    if (status != PEARE_STATUS_OK) peare_resource_context_free(out_context);
    return status;
}

peare_status peare_resource_get_archive_path(peare_resource_handle resource,
                                             peare_blob* out_path_utf8)
{
    if (!out_path_utf8) return PEARE_STATUS_INVALID_ARGUMENT;
    out_path_utf8->bytes = nullptr;
    out_path_utf8->length = 0;
    if (!peare_resource_snapshot_valid(resource)) return PEARE_STATUS_INVALID_HANDLE;
    const peare_blob& path = resource->primary.archive_path_utf8;
    if (!path.length) return PEARE_STATUS_NOT_APPLICABLE;
    return copyBytes(reinterpret_cast<const char*>(path.bytes), path.length,
                     out_path_utf8);
}

void peare_blob_free(peare_blob* blob)
{
    if (!blob)
        return;
    std::free(blob->bytes);
    blob->bytes = nullptr;
    blob->length = 0;
}

void peare_resource_context_free(peare_resource_context* context)
{
    if (!context)
        return;
    peare_blob_free(&context->source_name_utf8);
    peare_blob_free(&context->type_utf8);
    peare_blob_free(&context->identifier_utf8);
    peare_blob_free(&context->language_utf8);
    clearContext(context);
}

const char* peare_status_message(peare_status status)
{
    switch (status) {
    case PEARE_STATUS_OK: return "Success";
    case PEARE_STATUS_INVALID_ARGUMENT: return "Invalid argument";
    case PEARE_STATUS_INVALID_HANDLE: return "Invalid handle";
    case PEARE_STATUS_NOT_OPEN: return "No file is open";
    case PEARE_STATUS_NOT_FOUND: return "Resource not found";
    case PEARE_STATUS_OUT_OF_RANGE: return "Index out of range";
    case PEARE_STATUS_OPEN_FAILED: return "Unable to open input";
    case PEARE_STATUS_ALLOCATION_FAILED: return "Allocation failed";
    case PEARE_STATUS_INTERNAL_ERROR: return "Internal error";
    case PEARE_STATUS_NOT_APPLICABLE: return "Operation not applicable to this resource";
    case PEARE_STATUS_DECODE_FAILED: return "Resource decoding failed";
    case PEARE_STATUS_VALUE_NOT_DETERMINABLE: return "Known value could not be determined";
    case PEARE_STATUS_UNSUPPORTED_INFO: return "Information identifier is not supported";
    case PEARE_STATUS_INTEGRITY_FAILED: return "Resource integrity verification failed";
    case PEARE_STATUS_PASSWORD_REQUIRED: return "A password is required";
    case PEARE_STATUS_PASSWORD_INVALID: return "The password is incorrect or the archive is damaged";
    case PEARE_STATUS_PRIVATE_KEY_REQUIRED: return "A private key is required";
    case PEARE_STATUS_PRIVATE_KEY_INVALID: return "The private key is incorrect or the archive is damaged";
    case PEARE_STATUS_PASSWORD_OR_PRIVATE_KEY_REQUIRED: return "A password or private key is required";
    case PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_REQUIRED: return "The private key passphrase is required";
    case PEARE_STATUS_PRIVATE_KEY_PASSPHRASE_INVALID: return "The private key passphrase is incorrect or the key is damaged";
    case PEARE_STATUS_PRIVATE_KEY_KDF_LIMIT_EXCEEDED: return "The private key derivation work limit was exceeded";
    }
    return "Unknown status";
}
}




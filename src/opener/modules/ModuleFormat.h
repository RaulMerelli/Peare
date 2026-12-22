#pragma once

#include <QString>

namespace peare {

enum class ModuleFormat {
    Unknown,
    DosMZ,
    PE,
    NE,
    LE,
    LX,
    XEX,
    XBE,
    XUIZ,
    LIVE_PIRS,
    CON,
    OS2_PACK,
    SZDD,
    GZIP,
    XZ,
    SIEMENS_IMG,
    SIEMENS_ADONIS,
    SIEMENS_FWF,
    SIEMENS_FSF,
    ISO9660,
    DAA,
    WIM,
    FAT,
    UDF,
    UFS,
    EXFAT,
    VMDK,
    VHD,
    VDI,
    QCOW,
    QCOW2,
    VHDX,
    SDI,
    XVA,
    SWAP,
    LVM,
    EXT,
    NTFS,
    XFS,
    JFS,
    HPFS,
    SQUASHFS,
    CRAMFS,
    HFSPLUS,
    DMG,
    BTRFS,
    REGISTRY,
    BOOTCONFIG,
    CAB,
    RAW_DISK,
    ZIP,
    TAR,
    ASAR,
    LINUX_RAID,
    DYNAMIC_DISK,
    WINCE_ROM,
    FFU,
    OS2_EA,
    RESX,
    CUE_BIN,
    FLOPPY_IMAGE,
    PS3_PUP,
    APPX,
    MSIX,
    APPXBUNDLE,
    EAPPX,
    EMSIX,
    EAPPXBUNDLE,
    EMSIXBUNDLE,
    XAP,
    WAD,
    MTF,
    MDF_MDS,
    PARALLELS_HDD,
    PS2_ROMDIR,
    MSI,
    MSG,
    MAC_RESOURCE_FORK,
    APPLE_SINGLE,
    APPLE_DOUBLE,
    MAC_BINARY,
    WPI,
    BZIP2,
    AR,
    CPIO,
    UNIX_COMPRESS,
    UUE,
    LHA,
    SEVEN_ZIP,
    RAR4,
    RAR5,
    LZIP,
    ZSTD,
    ARJ,
    XAR,
    LZMA,
    INTEL_HEX,
    DEB,
    RPM,
    CHM,
    KWAJ,
    XBCOMPRESS,
    NSIS,
    ANDROID_SPARSE,
    ANDROID_SUPER,
    XNB,
    DXBC,
    NUP,
    XDBF,
    ANDROID_APK,
    TIBX,
    TIB,
    UNREAL_PAK,
    BINHEX,
    QUAKE_PAK,
    NARC,
    BROTLI,
    LZ4,
    XXE,
    YENC,
    MOTOROLA_SREC,
    TI_TXT,
    TEKTRONIX_HEX,
    ASCII85,
    ASCIIHEX,
    BASE64,
    BASE32,
    BASE16,
    QUOTED_PRINTABLE,
    ZPAQ,
    ACE,
    ALZ,
    EGG,
    ISZ,
    PMA,
    PEA,
    BLAKHOLE,
    UPX,
    SBL1,
    ELF_FIRMWARE,
    UEFI_FIRMWARE_VOLUME,
    SIMS3PACK,
    SYMBIAN_SIS,
    VEEAM_VBK,
    LITTLEFS,
    SPIFFS,
    JFFS2,
    JFFS,
    Erofs,
    MINIX,
    ROMFS,
    PRODOS,
    APPLE_DOS,
    ACORN_DFS,
    WATFORD_DFS,
    ADFS,
    F2FS,
    DC42,
    DART,
    TWOIMG,
    PASCAL,
    CPM,
    HFS,
    MFS,
    AMIGA_VOLUME,
    SYSV_BFS,
    QNX4,
    QNX6,
    BTOA
};

struct ModuleFormatInfo {
    ModuleFormat format = ModuleFormat::Unknown;
    quint32 headerOffset = 0;
    QString description;
    QString error;

    ModuleFormatInfo() = default;
    ModuleFormatInfo(ModuleFormat f, quint32 offset, const QString& desc, const QString& err)
        : format(f), headerOffset(offset), description(desc), error(err) {}

    bool isValid() const noexcept { return error.isEmpty() && format != ModuleFormat::Unknown; }
};

class ModuleFormatDetector final {
public:
    static ModuleFormatInfo detectFile(const QString &filePath);
    // Header-based detection over an in-memory buffer (a resource's first bytes).
    // Used for the cheap is-container peek; recognises formats identifiable from
    // a header (MZ/PE/NE/LE/LX, XBE/XEX/XUIZ, STFS, OS/2 PACK, SZDD, ISO).
    static ModuleFormatInfo detectBuffer(const QByteArray &data);
    // Strong-signature-only detection for arbitrary resource payloads. Unlike
    // detectBuffer(), this never performs structural scans and is therefore
    // safe to run over every executable resource using only a small prefix.
    static ModuleFormatInfo detectNestedBuffer(const QByteArray &data);
    // Extension-level specialization for ZIP-based application packages. The
    // ZIP module validates the required internal manifest before accepting it.
    static ModuleFormat zipPackageFormatForName(const QString &fileName);
    static QString formatName(ModuleFormat format);
};

} // namespace peare

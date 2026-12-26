# Supported Formats

This document lists format variants supported by Peare. It separates formats
opened by the Reader and Writer from payloads interpreted by the Decoder.

`Extension` lists common file-name suffixes. A dash means that the format has
no fixed suffix, or that it normally exists inside another file or volume.

`Read` means that PeareOpener can open the listed variant. `Write: Yes` means
that PeareWriter can create the variant from zero and perform every applicable
CUD operation on existing targets. It does not mean that every other feature
of the format is supported.

Resources inside a file are not separate readable or writable formats. The
Opener returns resource payloads. PeareDecoder interprets supported payloads.
Writer support for a parent format does not imply support for editing its
embedded resources.

See [Archive reader limits](formats/READER_LIMITATIONS.md) for unsupported
archive variants.

See [ZIP package compatibility](formats/ZIP_PACKAGE_COMPATIBILITY.md) for
package-specific limits on ZIP-based files.

## Reader and Writer

### Filesystems

| Format | Description | Read | Write |
|---|---|---:|---:|
| FAT file system | FAT12, FAT16, and FAT32 | Yes | Yes |
| exFAT file system | exFAT 1.0 | Yes | Yes |
| NTFS file system | NTFS 1.0, 1.1, 1.2, and 3.1 validated on 512-byte sectors; named `$DATA` streams. NTFS 1.0 validation covers opening and enumerating an empty volume. | Yes | Yes |
| Ext2 file system | Ext2 volumes | Yes | Yes |
| Ext3 file system | Ext3 volumes | Yes | Yes |
| Ext4 file system | Ext4 volumes with supported feature flags | Yes | Yes |
| XFS file system | XFS versions 4 and 5 | Yes | No |
| JFS file system | JFS1 versions 1 and 2 | Yes | No |
| HPFS file system | OS/2 HPFS | Yes | No |
| Btrfs file system | Single-device volumes | Yes | No |
| SquashFS file system | SquashFS version 4 | Yes | No |
| CramFS file system | [CramFS](formats/CRAMFS.md): both byte orders, boot padding, shifted roots, extended block pointers, XIP and holes | Yes | No |
| LittleFS file system | On-disk 1.1, 2.0 and 2.1, standalone block images; see [LittleFS](formats/LITTLEFS.md) | Yes | No |
| SPIFFS file system | Standalone flash images with 16-bit object and page indices; see [SPIFFS](formats/SPIFFS.md) | Yes | No |
| JFFS2 file system | Standalone flash images; see [JFFS2](formats/JFFS2.md) for codec and verification coverage | Yes | No |
| JFFS file system | Version 1 flash images; see [JFFS](formats/JFFS.md) for coverage | Yes | No |
| EROFS file system | Block and chunk layouts, compressed extents, fragments and metadata boxes; see [EROFS](formats/EROFS.md) | Yes | No |
| F2FS file system | Checkpoint, NAT, inline and indexed data, sparse files and compressed clusters; see [F2FS](formats/F2FS.md) | Yes | No |
| MINIX file system | V1, V2 and V3; see [MINIX](formats/MINIX.md) for coverage | Yes | No |
| ROMFS file system | Standard big-endian ROMFS; see [ROMFS](formats/ROMFS.md) for coverage | Yes | No |
| System V BFS file system | UnixWare boot filesystem; see [System V BFS](formats/SYSV_BFS.md) | Yes | No |
| BeFS file system | BeOS R3.1, R4.5 and R5 x86 samples; 1 KiB blocks; see [BeFS](formats/BEFS.md) | Yes | No |
| Microsoft ReFS file system | ReFS 3.4, sampled 4 KiB-cluster linear containers; see [ReFS](formats/REFS.md) for scope and limits | Yes | No |
| QNX 4 file system | 512-byte volumes; see [QNX 4](formats/QNX4.md) for verified coverage | Yes | No |
| QNX 6 Power-Safe file system | See [QNX 6](formats/QNX6.md) for verified coverage and limits | Yes | No |
| ProDOS file system | Raw ProDOS block-order and DOS 3.3 sector-order images; seedling, sapling, tree, and GS/OS forks; see [ProDOS](formats/PRODOS.md) | Yes | No |
| Apple Pascal file system | UCSD Apple Pascal contiguous files in block-order and 140/160 KiB DOS-order images; see [Apple Pascal](formats/APPLE_PASCAL.md) | Yes | No |
| Apple II CP/M file system | 140 KiB SoftCard and 800 KiB CP/AM layouts; see [Apple II CP/M](formats/APPLE_CPM.md) | Yes | No |
| HFS file system | Classic Macintosh HFS, data and resource forks, overflow extents; see [HFS](formats/HFS.md) | Yes | No |
| MFS file system | Macintosh MFS flat volumes, data and resource forks; see [MFS](formats/MFS.md) | Yes | No |
| Apple DOS file system | DOS 3.2/3.3; 13-, 16-, and 32-sector geometries including tested 50-track/32-sector and 80-track/16-sector images; see [Apple DOS](formats/APPLE_DOS.md) | Yes | No |
| Acorn DFS file system | Standard Acorn DFS 40/80-track SSD and DSD images, interleaved and sequential side layouts; see [Acorn DFS](formats/ACORN_DFS.md) | Yes | No |
| Watford DFS file system | Watford extended catalogue, up to 62 files; 40/80-track SSD and DSD, interleaved and sequential side layouts; see [Watford DFS](formats/WATFORD_DFS.md) | Yes | No |
| Acorn ADFS file system | Old-map S/M/L and D formats; zoned-map E/F/G and E+/F+/G+; interleaved and sequential 640 KiB layouts; see [Acorn ADFS](formats/ADFS.md) | Yes | No |
| HFS+ / HFSX file system | Standalone HFS+/HFSX and HFS-wrapped HFS+; see [HFS](formats/HFS.md) | Yes | No |
| UDF file system | UDF Type 1 partitions | Yes | No |
| UFS1 file system | Traditional UFS1 layout, including Solaris/SPARC big-endian volumes | Yes | No |
| UFS2 / FFS2 file system | BSD disklabel and GPT volumes, including FreeBSD UFS2 | Yes | No |
| Linux swap | Versions 1 and 2 | Yes | No |
| Linux LVM2 | Single-PV linear and striped volumes | Yes | No |
| Linux MD RAID | RAID1, metadata versions 0.90 and 1.x | Yes | No |
| Windows Dynamic Disk | Concatenated and striped LDM volumes | Yes | No |
| PlayStation 2 ROMDIR / IOPRP | BIOS and reboot-image file systems | Yes | No |

### Virtual Hard Disks

| Extension | Format | Description | Read | Write |
|---|---|---|---:|---:|
| `.vmdk` | monolithicSparse | Sparse extent, versions 1 and 2 | Yes | Yes |
| `.vmdk` | twoGbMaxExtentSparse | Split sparse extents, versions 1 and 2 | Yes | Yes |
| `.vmdk` | monolithicFlat | Monolithic flat extent | Yes | Yes |
| `.vmdk` | twoGbMaxExtentFlat | Split flat extents | Yes | Yes |
| `.vmdk` | streamOptimized | Version 3 compressed extent | Yes | Yes |
| `.vhd` | Fixed | Fixed disk | Yes | Yes |
| `.vhd` | Dynamic | Dynamic disk | Yes | Yes |
| `.vhd` | Differencing | Differencing disk | No | No |
| `.vhdx` | Fixed | Fixed disk with 512-byte or 4Kn logical sectors | Yes | Yes |
| `.vhdx` | Dynamic | Dynamic disk with 512-byte or 4Kn logical sectors | Yes | Yes |
| `.vhdx` | Differencing / dirty log | Differencing disks and dirty-log recovery | No | No |
| `.vdi` | Version 0.2, type 2 | Legacy fixed/preallocated image | Yes | Yes |
| `.vdi` | Version 0.2, type 1 | Legacy normal/dynamic image | Yes | Yes |
| `.vdi` | Version 1.1, type 2 | Fixed/preallocated image | Yes | Yes |
| `.vdi` | Version 1.1, type 1 | Normal/dynamic image | Yes | Yes |
| `.vdi` | Types 3 and 4 | Undo and differencing images require a parent | No | No |
| `.qcow` | QEMU disk image | Version 1 | Yes | No |
| `.qcow2` | QEMU disk image | Versions 2 and 3 | Yes | No |
| `.qed` | QEMU Enhanced Disk | Sparse clusters, zero clusters and local backing chains; see [QED](formats/QED.md) | Yes | No |
| `.cow` | Legacy QEMU / UML COW | Sector bitmap and local backing chains; see [COW](formats/COW.md) | Yes | No |
| `.cloop`, `.ci`, `.uci`, or no suffix | Compressed loop | Historical indexes and V2/V4 block layouts; see [cloop](formats/CLOOP.md) | Yes | No |
| `.img`, `.redolog`, or no suffix | Bochs disk | Sparse, growing, undoable and volatile redologs; flat images use raw disk detection. See [Bochs](formats/BOCHS.md). | Yes | No |
| `.hdd` | Parallels disk image | Expandable sparse disk images | Yes | No |

### Backups and Deployment Images

| Extension | Format | Description | Read | Write |
|---|---|---|---:|---:|
| `.mtf`, `.bkf` | Microsoft tape backup | MTF and NTBackup BKF | Yes | No |
| `.tib` | Acronis True Image Backup | Reader scope and limits: [Acronis TIB/TIBX compatibility](formats/ACRONIS_READER.md) | Yes | No |
| `.tibx` | Acronis TIBX backup | Reader scope and limits: [Acronis TIB/TIBX compatibility](formats/ACRONIS_READER.md) | Yes | No |
| `.vbk`, `.vib`, `.vrb` | Veeam backup | VBR 13 forward chains and a two-point reverse chain verified; encryption unsupported. See [Veeam Backup Reader](formats/VEEAM_VBK.md). | Yes | No |
| `.Sims3Pack` | The Sims 3 package | Package files and associated resources listed by its XML manifest | Yes | No |
| `.wim` | Windows imaging format | Single-part images with Store, XPRESS, or LZX compression | Yes | Yes |
| `.swm` | Split Windows image set | Split image sets | Yes | No |
| `.ffu` | Firmware update image | Windows Phone and desktop versions 1 and 2 | Yes | No |
| `.sdi` | System deployment image | System Deployment Image sections | Yes | No |

### Disk Images

| Extension | Format | Description | Read | Write |
|---|---|---|---:|---:|
| `.img` | Android sparse image | Version 1.0 RAW, FILL, DONT_CARE, and CRC32 chunks | Yes | No |
| `.img` | Android dynamic-partition super image | LP metadata versions 10.0-10.2; one backing block device; linear and zero extents | Yes | No |
| `.adf` | Amiga floppy image | 880 KiB OFS and FFS volumes, including international and directory-cache variants | Yes | No |
| `.hdf`, `.rdb`, `.rdisk` | Amiga RDB disk | RDB partitions and standalone OFS/FFS, standard-layout PFS3, and SFS0/SFS2 volumes; variant limits are documented in [Amiga disk filesystems](formats/AMIGA_RDB.md) | Yes | No |
| `.adz` | Amiga compressed floppy image | Single-member GZIP stream containing an 880 KiB floppy image with a valid Amiga DOS file system | Yes | No |
| `.dms` | Amiga DiskMasher archive | NOCOMP, SIMPLE/RLE, QUICK, MEDIUM, DEEP, HEAVY1, HEAVY2, solid tracks, DD/HD images, partial tracks, attached banner and FILE_ID.DIZ; encrypted archives require a password. FMS file archives are not disk images. See [Amiga DMS](formats/AMIGA_DMS.md). | Yes | No |
| `.img`, `.ima`, `.vfd` | Raw floppy image | Standard raw floppy images | Yes | Yes |
| `.imz` | WinImage floppy image | Unencrypted ZIP-compatible image with one standard-capacity `.ima` or `.img` member | Yes | No |
| `.image`, `.dc42` | Apple Disk Copy 4.2 | GCR and MFM disk data, optional sector tags and checksums; see [DC42](formats/DC42.md). | Yes | No |
| `.dart`, `.image` | Apple DART | Fast RLE, best LZHUF and raw chunks; see [DART](formats/DART.md). | Yes | No |
| `.2mg`, `.2img` | Apple II 2IMG | DOS and ProDOS sectors, standard 13/16-sector nibbles and metadata; see [2IMG](formats/2IMG.md). | Yes | No |
| `.dsk` | OS/2 XDF floppy image | 3.5-inch, 1.84 MiB XDF | Yes | Yes |
| `.img`, `.ima`, `.raw` | Raw MBR/GPT disk | MBR and GPT partitioned disks | Yes | Yes |
| varies | Apple Partition Map | Partitioned disk images | Yes | No |
| `.iso` | Optical-disc image | Reader: Joliet, standard, and raw Mode 2 images. Writer: create and update 2048-byte-sector Joliet and ISO 9660 Level 1 images. Level 1 accepts ASCII 8.3 names, stores them uppercase, and limits directory depth to eight. | Yes | Yes |
| `.cso` / `.zso` | Compressed ISO | CISO v0/1/2 and ZISO v1; Deflate, LZ4 and stored blocks, ISO 9660/Joliet and UDF payloads. See [CSO and ZSO](formats/CSO.md). | Yes | No |
| `.dax` | Compressed ISO | DAX v0/v1, zlib and non-compressed areas, ISO 9660/Joliet and UDF payloads. See [DAX](formats/DAX.md). | Yes | No |
| `.isz` | UltraISO compressed ISO image | ISZ version 1; stored, zlib, BZip2, zero chunks, AES-128/192/256, and split sets. Reserved legacy password mode ID 1 is rejected. See [ISZ Reader](formats/ISZ_READER.md). | Yes | No |
| `.daa` | PowerISO Direct Access Archive | DAA 1.0; raw Deflate chunks, password-protected images, and numbered split volumes. Payload must contain ISO 9660 or UDF. | Yes | No |
| `.bin`, `.cue` | CDRWIN multi-track image | Multi-track optical-disc images | Yes | No |
| `.nrg` | Nero optical-disc image | NERO and NER5 trailers; ETNF/ETN2 and DAOI/DAOX track tables; CUEX/CUES points; Mode 1/Mode 2 data and audio extents. See [NRG](formats/NRG.md) for parsing and validation limits. | Yes | No |
| `.mdf`, `.mds` | Alcohol disc image | MDF images with MDS descriptors | Yes | No |
| `.dmg` | Apple disk image | UDIF disk images | Yes | No |
| `.sparsebundle` | Apple sparsebundle | Directory-backed, unencrypted backing-store version 1; see [Sparsebundle](formats/SPARSEBUNDLE.md) | Yes | No |
| `.sparseimage` | Apple sparseimage | Single-file unencrypted UDSP version 3, including chained band tables; see [Sparseimage](formats/SPARSEIMAGE.md) | Yes | No |
| `.hdx` | 86Box Extended HDI | 512-byte sectors and nested partitions; see [HDX](formats/HDX.md) | Yes | No |
| `.nhd` | T98-Next NHD | CHS disk images with 256 to 4096-byte sectors; see [NHD](formats/NHD.md) | Yes | No |
| `.xva` | Xen virtual appliance | Xen virtual appliances | Yes | No |

### Archives and Packages

| Extension | Format | Description | Read | Write |
|---|---|---|---:|---:|
| `.zip` | General-purpose archive | Store, Shrink, Implode, Deflate, Deflate64, BZip2, LZMA, DCL Implode, ZIPX methods, and ZIP64; Writer methods are tracked in [ZIP package compatibility](formats/ZIP_PACKAGE_COMPATIBILITY.md) | Yes | Yes |
| `.zipx` | WinZip extension archive | XZ, Zstandard, PPMd, WavPack, MP3, and JPEG compression; Writer method coverage is tracked in [ZIP package compatibility](formats/ZIP_PACKAGE_COMPATIBILITY.md) | Yes | Yes |
| `.7z`, `.exe` (SFX) | 7-Zip | 7z archives, including console, GUI, and installer-style PE SFX with optional configuration; see [7-Zip SFX reader](formats/7Z_SFX_READER.md) | Yes | Yes |
| `.alz` | ALZip archive | Stored, Deflate, obfuscated Deflate, ALZ DLZ BZip2, BZip2, ZipCrypto, and split volumes; see [ALZ Reader](formats/ALZ_READER.md) for evidence and limits. | Yes | No |
| `.egg` | ALZip EGG archive | Store, Deflate, BZip2, LZMA, AZO, ZipCrypto, AES, LEA, solid, and split volumes; see [EGG Reader](formats/EGG_READER.md). | Yes | No |
| `.ace` | ACE archive | ACE 1.x and ACE 2.0 archives; coverage and limits are listed in [ACE Reader](formats/ACE_READER.md). | Yes | No |
| `.bh` | BlakHole archive | Stored, Fuse/LZH, and raw Deflate methods; password-protected members. See [BlakHole Reader](formats/BLAKHOLE_READER.md) for verified scope and limits. | Yes | No |
| `.zpaq` | ZPAQ | Level 1/2 streaming and journal archives, entropy models, encrypted archives, and multipart input. Encrypted archives require the `.zpaq` suffix because encryption removes the signature. See [ZPAQ Reader](development/ZPAQ_READER.md). | Yes | No |
| `.pea` | PEA | Revisions 1.0-1.6; PCOMPRESS0-3, split volumes, supported checksums, AES/Twofish/Serpent encryption, and PBKDF2/scrypt/hybrid cascades; see [PEA Reader](formats/PEA_READER.md) | Yes | No |
| `.pak` | Unreal Engine PAK | Reader variants, encrypted-key syntax, codec coverage, and limits are listed in [Unreal PAK Reader](formats/UNREAL_PAK.md). | Yes | No |
| `.pak` | Quake PAK | `PACK` directory archive; entries are exposed as uncompressed byte ranges. See [Quake PAK](formats/QUAKE_PAK.md). | Yes | Yes |
| `.narc` | Nintendo DS NARC | Nitro FATB/FNTB/FIMG archive; named and unnamed file entries. See [NARC](formats/NARC.md). | Yes | Yes |
| `.exe` | NSIS | Nullsoft Scriptable Install System installers | Yes | No |
| `.exe`, `.dll` | UPX-compressed PE | PE32 x86 and PE32+ AMD64; PackHeader revisions 10-14; NRV2B/2D/2E methods 2-10 and LZMA method 14; filters 0 and 0x49. Restores sections, imports, relocations, exports, and resources; see [UPX Reader](formats/UPX_READER.md) for tested combinations and reconstruction limits. | Yes | No |
| `.rar` | Version 4 archive | RAR 4.x format | Yes | Yes |
| `.rar` | Version 5 archive | RAR 5 format, algorithm version 0 | Yes | Yes |
| `.rar` | Version 7 archive | RAR 5 format, algorithm version 1 | Yes | Yes |
| `.nup` | Nintendo Switch content package | Base, update, and add-on trees; raw and Zstandard file payloads | Yes | No |
| `.as` (common) | AppleSingle file | Versions 1 and 2; entry payloads are exposed unchanged. See [AppleSingle](formats/APPLE_SINGLE.md). | Yes | No |
| `-` | AppleDouble header | Versions 1 and 2; exposes embedded metadata/resource fork entries, not the companion data fork. See [AppleDouble](formats/APPLE_DOUBLE.md). | Yes | No |
| `.bin`, `.macbin` | MacBinary | Versions I, II, and III; exposes header, forks, optional headers/comments, and trailing data. See [MacBinary](formats/MAC_BINARY.md). | Yes | No |
| `.hqx` | BinHex 4.0 | Decodes the text encoding and RLE; validates header and fork CRCs; exposes header, data fork, and resource fork. See [BinHex](formats/BINHEX.md). | Yes | No |
| `.apk` | Android package | ZIP package contents; v2/v3/v3.1 signatures, content digests, and key-rotation lineage verified. Windows reports DSA/SHA-256 as unsupported. See [Android APK](formats/ANDROID_APK.md). | Yes | Yes |
| `.sis`, `.sisx` | Symbian installation package | EPOC Release 3-6 and Symbian OS 9.x+ package payloads; signatures are not verified. See [Symbian SIS/SISX](formats/SYMBIAN_SIS.md). | Yes | No |
| `.tar` | Uncompressed archive | V7 and USTAR | Yes | Yes |
| `.tar.gz`, `.tgz` | GZIP-compressed archive | USTAR archive in an RFC 1952 stream | Yes | Yes |
| `.tar.bz2`, `.tbz`, `.tbz2` | BZIP2-compressed archive | USTAR archive in a BZIP2 stream; compression levels 1-9 | Yes | Yes |
| `.tar.zst`, `.tzst`, `.tar.zstd` | Zstandard-compressed archive | USTAR archive in a Zstandard frame; compression levels -5 to 22 | Yes | Yes |
| `.tar.z`, `.taz` | Unix-compress archive | USTAR archive in a Unix compress stream; block and non-block modes, code widths 9-16 bits | Yes | Yes |
| `.tar.xz`, `.txz` | XZ-compressed archive | USTAR archive in an XZ stream; XZ filter chains and integrity checks | Yes | Yes |
| `.tar.lzma` | LZMA-compressed archive | USTAR archive in an LZMA-alone stream; compression levels 1-9 | Yes | Yes |
| `.wpi` | OS/2 WarpIN | Raw revision 3 and 4 packages; stored and bzip2-compressed payloads. Self-extracting EXE packages are not included. | Yes | No |
| `.rpm` | Red Hat package | Versions 3 and 4 with CPIO payloads | Yes | Yes |
| `.cab` | Microsoft Cabinet | Uncompressed, MSZIP, LZX (window sizes 15 to 21), and Quantum (window sizes 10 to 21) | Yes | No |
| `.chm` | Microsoft Compiled HTML Help | ITSF versions 2 and 3 with LZX-compressed content | Yes | No |
| `.asar` | Electron archive | Packed and unpacked members | Yes | No |
| `.gz`, `.gzip`, `.tgz` | GZIP | RFC 1952 streams, including concatenated members; the Writer creates one member per selected input file. The Reader also opens `.tgz` streams. | Yes | Yes |
| `.xz`, `.txz` | XZ | LZMA2, Delta and x86/PowerPC/IA-64/ARM/ARM Thumb/SPARC/ARM64/RISC-V BCJ filters, concatenation, padding, and no check, CRC32, CRC64, or SHA-256 checks | Yes | Yes |
| `.lzma` | LZMA-alone | LZMA stream with declared unpacked size; Writer levels 1-9 | Yes | Yes |
| varies | OS/2 PACK | IBM and Microsoft PACK version 1 | Yes | No |
| varies | OS/2 PACK2 | FTCOMP `fT19` and `fT21` streams; see [PACK2 verification](formats/OS2_PACK2.md) | Yes | No |
| `.bz2`, `.bzip2`, `.tbz`, `.tbz2` | Block-sorted compression stream | Levels 1-9; multi-block and concatenated streams; the Writer creates one member per selected input file | Yes | Yes |
| `.z` | Unix compress | LZW block and non-block modes, code widths 9-16 bits; one input file per stream | Yes | Yes |
| `.lz`, `.tlz` | Lzip | Version 1 members, including concatenated members; Writer levels 0-9 | Yes | Yes |
| `.zst` | Zstandard frame | Standard dictionary-free frames, including concatenated and checksummed frames; Writer levels -5 through 22 | Yes | Yes |
| `.br` | Brotli stream | RFC 7932; standalone discovery requires `.br` because streams have no magic signature; trailing bytes are rejected; no stream checksum. See [Brotli Stream Reader](formats/BROTLI_STREAM.md). | Yes | No |
| `.lz4` | LZ4 stream | Standard and legacy frames; linked/independent blocks, concatenated frames, skippable frames, and supported checksums. External dictionaries are not supported. See [LZ4 Stream Reader](formats/LZ4_STREAM.md). | Yes | No |
| `.a` | Unix ar | GNU and BSD archives with short and extended member names; thin archives are not supported | Yes | Yes |
| `.arj` | Compressed archive | Methods 0-4, legacy, GOST40, GOST256, and GOST256L password encryption, and split volumes | Yes | No |
| `.xar` | Extensible archive | Version 1 with stored, zlib, or bzip2 file data | Yes | Yes |
| `.pkg` | Apple flat installer package | XAR-based package layout and package metadata | Yes | No |
| `.cpio` | Copy-in/copy-out archive | SVR4 `newc` and CRC, POSIX `odc`, afio large ASCII, and old binary little- and big-endian archives | Yes | Yes |
| `.deb`, `.udeb` | Debian package | Version 2.0; raw or gzip/xz/zstd control TAR, plus raw/gzip/xz/zstd/bzip2/lzma data TAR | Yes | Yes |
| `.lha`, `.lzh`, `.pma` | LHA / LZH / PMarc | LHA/LZH archives; PMarc `-pm0-`, `-pm1-`, and `-pm2-` methods. See [PMA reader](formats/PMA.md). | Yes | No |
| `.wad` | Doom resource archive | IWAD and PWAD variants | Yes | Yes |
| `.wad` | Quake resource archive | WAD2 variant; raw lumps | Yes | Yes |
| `.wad` | Half-Life resource archive | WAD3 variant; raw, untyped lumps (no GoldSrc texture encoding) | Yes | Yes |
| `.appx`, `.msix` | Windows application package | ZIP package with a validated application manifest | Yes | Yes |
| `.eappx`, `.emsix` | Encrypted APPX / MSIX | EAPPX and EMSIX envelopes | Yes | No |
| `.appxbundle` | Windows application bundle | ZIP bundle with a validated bundle manifest | Yes | Yes |
| `.eappxbundle`, `.emsixbundle` | Encrypted APPXBUNDLE | EAPPXBUNDLE and EMSIXBUNDLE envelopes | Yes | No |
| `.xap` | Silverlight / Windows Phone package | ZIP package with a validated application manifest | Yes | Yes |
| `.xap` | PlayReady XAP envelope | PlayReady-protected XAP packages | Yes | No |

### Encodings

| Extension | Format | Description | Read | Write |
|---|---|---|---:|---:|
| `.uue`, `.uu`, `.b64` | UUencode | Classic and GNU Base64 blocks; flat member create and update | Yes | Yes |
| `.xxe`, `.xx` | XXencode | Classic XX alphabet and translation-table blocks | Yes | No |
| `.a85`, `.ascii85` | Adobe ASCII85 | PostScript/PDF ASCII85 data, wrapped or filter form; validates tuples and `~>` end marker | Yes | No |
| `.btoa`, `.btoa5` | btoa | Classic and xbtoa5 streams; validates sizes and checksums, including version 5 line checksums | Yes | No |
| `.z85` | Z85 | ZeroMQ base-85 alphabet and complete five-character groups; suffix required | Yes | No |
| `.ahx`, `.asciihex` | Adobe ASCIIHex | PostScript/PDF ASCIIHex stream; ignores Adobe whitespace and validates `>` end marker | Yes | No |
| `.base64`, `.base64url` | Base64 | RFC 4648 standard and URL-safe alphabets; suffix fallback after full-stream validation | Yes | No |
| `.base32`, `.base32hex` | Base32 | RFC 4648 standard and extended-hex alphabets; suffix selects alphabet and full-stream validation | Yes | No |
| `.base16`, `.hexbytes` | Base16 | RFC 4648 hexadecimal alphabet; requires paired digits, without whitespace or terminator | Yes | No |
| `.qp`, `.quoted-printable` | Quoted-Printable | RFC 2045 encoded bodies; validates CRLF, 76-character lines, escapes, and trailing whitespace | Yes | No |
| varies | yEnc | Single-part and multipart blocks; validates declared sizes and CRC32 values | Yes | No |

### Binaries

| Extension | Format | Description | Read | Write |
|---|---|---|---:|---:|
| `.exe` | DOS MZ executable | DOS MZ executables | Yes | No |
| `.exe`, `.dll` | Windows NE executable | 16-bit Windows NE | Yes | No |
| `.exe`, `.dll` | OS/2 NE executable | OS/2 NE | Yes | No |
| varies | Windows PE executable | 32-bit and 64-bit PE | Yes | No |
| varies | OS/2 LE executable | OS/2 LE | Yes | No |
| varies | OS/2 LX executable | OS/2 LX | Yes | No |
| `.xbe` | Xbox XBE executable | Original Xbox XBE | Yes | No |
| `.xex` | Xbox 360 executable | XEX1 and XEX2 | Yes | No |
| `.hex`, `.ihx` | Intel HEX firmware records | Record types 00-05, 32-bit extended addressing, checksums, and sparse data segments | Yes | No |
| `.srec`, `.s19`, `.s28`, `.s37` | Motorola S-Record firmware | S0-S3 and S5-S9 records; validates checksums and optional record counts, preserves sparse addresses, rejects overlaps. See [Motorola S-Record Reader](formats/MOTOROLA_SREC.md). | Yes | No |
| `.mbn`, `.bin` | Qualcomm SBL1 boot image | 80-byte SBL header, image ID `0x15`, code, optional signature and certificate-chain sections; exposes raw bytes and does not verify signatures. See [Qualcomm SBL1 Reader](formats/QUALCOMM_SBL1.md). | Yes | No |
| `.elf` | ARM ELF firmware image | ELF32 `EM_ARM`, ELF64 `EM_AARCH64`, and observed ELF64 `e_machine=40`; bounded header, program-header, segment, section-header, and section payload access. See [ELF Firmware Reader](formats/ELF_FIRMWARE.md). | Yes | No |
| `.fd`, `.fv`, `.rom` | UEFI firmware volume | PI firmware-volume headers, FFS2/FFS3 files, section payloads, and nested volumes in ELF load segments. Compressed encapsulated sections are exposed as stored bytes. See [UEFI Firmware Volume Reader](formats/UEFI_FIRMWARE_VOLUME.md). | Yes | No |
| `.txt` | Texas Instruments TI-TXT firmware | 16-bit sections, sparse memory ranges, optional initial data at address zero, and mandatory `q` terminator. See [TI-TXT Reader](formats/TI_TXT.md). | Yes | No |
| `.tek`, `.tekhex` | Tektronix Extended HEX firmware | Data, symbol, and termination records; variable-width 64-bit addresses, checksums, and sparse segments. See [Tektronix Extended HEX Reader](formats/TEKTRONIX_HEX.md). | Yes | No |
| `.dxbc` | DirectX Shader Container | Version 1 containers; validated chunk table and lazy raw chunk access | Yes | No |
| `.xdbf`, `.gpd` | Xbox 360 database | Version 1.0 records, title string, and image records | Yes | No |
| `.xnb` | XNA / MonoGame content | Versions 4 and 5; uncompressed, LZX, and raw LZ4; metadata and serialized root asset, with Color Texture2D preview | Yes | No |
| `.resx` | .NET resource XML | .NET XML resource files | Yes | No |
| `.msi`, `.msm`, `.msp`, `.mst`, `.pcp`, `.cub` | Windows Installer CFB | Windows Installer compound files | Yes | No |
| `.msg` | Outlook message | Outlook MSG files | Yes | No |
| varies | Apple resource fork | Generic Apple resource records, including data-fork resource maps | Yes | No |
| varies | OS/2 FEALIST | OS/2 extended-attribute files | Yes | No |
| varies | Microsoft Compress | SZDD variants A and B | Yes | No |
| varies | Microsoft KWAJ compression | Methods 0, 1, 2, 3, and 4 | Yes | No |
| varies | Microsoft XBCOMPRESS | LZMS and MSZIP | Yes | No |
| `.pup` | PlayStation 3 update package | Version 1 | Yes | No |
| `.img` | Siemens ProSave image | Siemens HMI image | Yes | No |
| `.fwf` | Siemens ProSave firmware | Siemens HMI firmware | Yes | No |
| `.fsf` | Siemens file system image | Filesystem content and metadata | Yes | No |
| varies | Siemens ADONIS / SMART_OS | ADONIS and SMART_OS images | Yes | No |
| `.hex`, `.ihx` | Intel HEX | Data records, checksums, and segment or linear addresses | Yes | Yes |
| varies | Windows CE ROM / IMGFS | Windows CE ROM and IMGFS variants | Yes | No |
| varies | Windows Registry hive | Windows Registry hive files | Yes | No |
| `.bcd` | Windows boot configuration | Boot entry data | Yes | No |

## Decoder

The Decoder interprets raw files and payloads from Reader formats. The tables
list the raw input formats that the Decoder recognizes. For embedded resource
types, see [Resource compatibility](formats/RESOURCE_COMPATIBILITY.md).

### Images

| Extension | Format | Description |
|---|---|---|
| `.png` | Portable Network Graphics | Raster image format |
| `.jpg`, `.jpeg` | Joint Photographic Experts Group image | JPEG image |
| `.pcx`, `.pcc` | ZSoft raster image | PCX and PCC variants |
| `.gif` | Graphics Interchange Format | GIF87a and GIF89a variants |
| `.bmp`, `.dib` | Windows DIB, CORE header | 12-byte `BITMAPCOREHEADER`, 1-, 2-, 4-, 8-, and 24-bit pixels |
| `.bmp`, `.dib` | Windows DIB, INFO header | `BITMAPINFOHEADER` and later headers, 1-, 2-, 4-, 8-, 16-, 24-, and 32-bit pixels, `BI_RGB`, `BI_RLE4`, `BI_RLE8`, and `BI_BITFIELDS` |
| `.bmp`, `.dib` | OS/2 bitmap 1.x | 1-, 2-, 4-, and 8-bit indexed images |
| `.bmp`, `.dib` | OS/2 bitmap 2.x | `BITMAPINFOHEADER2`, uncompressed, monochrome Huffman 1D, RLE4, RLE8, and RLE24 |
| `.arr`, `.bmp` | OS/2 bitmap array | Array containers with one or more bitmap images |
| `.tif`, `.tiff` | Tagged image file format | Raster image format |
| `.ico` | Icon image | Windows icon image |
| `.cur` | Cursor image | Windows cursor image |
| `.wmf` | Windows Metafile | Metafile image |
| `.emf` | Enhanced Metafile image | Vector image format |
| — | Doom patch lump (`WAD_DOOM_PATCH`) | Column-post picture with the palette from `PLAYPAL` |
| — | Doom sprite lump (`WAD_DOOM_SPRITE`) | Column-post sprite with the palette from `PLAYPAL` |
| — | Doom wall texture definitions (`TEXTURE1`, `TEXTURE2`) | Composite textures built from `WAD_TEXTUREX`, `PNAMES`, and Doom patch lumps |
| — | Siemens / Microwindows `MWIMAGEHDR` | Raw indexed and true-color images, 1, 2, 4, 8, 16, 24, and 32 bpp |
| — | Xbox `XBE_LOGO_RLE` | Raw run-length encoded Xbox logo image |

### Structured data

| Extension | Format | Description |
|---|---|---|
| — | Android Binary XML (AXML) | Compiled Android XML resources, including `AndroidManifest.xml` |

### Fonts

| Extension | Format | Description |
|---|---|---|
| `.fnt` | Windows bitmap font | Versions 1.0, 2.0, and 3.0 |
| `.fnt` | OS/2 bitmap and outline font | OS/2 font data |
| `.bdf`, `.afb` | Bitmap Distribution / Sun ASCII font | BDF and AFB variants |
| `.vfont` | Berkeley / Sun VFONT | Berkeley and Sun VFONT bitmap fonts |
| `.fb` | Sun X11/NeWS binary bitmap font | Legacy and extended CJK tables |
| `.dwf` | DECwindows Font (DWF), legacy | ULTRIX/UWS 75 dpi and 100 dpi compiled bitmap fonts |
| `.dwf` | DECwindows Font (DWF), MIT X11 | MIT X11 compiled bitmap font variant |
| `.dwf` | DECwindows Font (DWF), CompX10 | DEC CompX10 compiled bitmap font variant |
| `.bmf` | ByteMap font | Versions 1.1 and 1.2 |
| `.psf` | PC Screen font | Versions 1 and 2 |
| `.pcf` | Portable compiled bitmap font | PCF font data |
| `.snf` | X11 server font | Version 4, little-endian |
| `.fzx` | ZX Spectrum proportional font | Proportional bitmap font data |
| `.pk` | TeX Packed Font (PK) | Short, extended, and long packet forms |
| `.afm` | Adobe font metrics | Outline rendering is not supported |
| `.pfm` | Printer font metrics | Binary metrics; outline rendering is not supported |
| `.pfa`, `.pfb` | PostScript Type 1 | ASCII PFA and binary PFB |
| `.ps` | PostScript Type 3 | Type 3 fonts with supported path operators |
| `.svg` | SVG Font | SVG 1.1 embedded fonts |
| `.sfn` | Scalable screen font | SFN2 fonts and SFNC collections |
| `.ttf`, `.ttc` | TrueType | TrueType fonts and collections |
| `.otf`, `.ttc` | OpenType | CFF/CFF2 OpenType fonts and collections |
| `.woff` | Web Open Font Format | WOFF 1.0 |
| `.woff2` | Web Open Font Format 2 | WOFF2 |
| `.eot` | Embedded OpenType | EOT 1.0, 2.0.1, and 2.0.2 |
| `.shp`, `.shx` | AutoCAD source / compiled font | SHP source fonts and compiled SHX fonts |
| `.fch`, `.tfch` | Amiga bitmap font | FCH and supported TFCH font data |
| `.anim` | Amiga AnimFont | IFF FORM ANIM brush fonts |
| — | Apple resource-fork font records | sfnt, NFNT/FONT bitmap strikes, and FOND metadata |

# PeareWriter C API

Header:

```c
#include <peare/peare_writer.h>
```

PeareWriter creates and updates containers. Its C ABI does not depend on
PeareOpener. The GUI reads format and variant IDs from Writer descriptors and
passes the selected IDs to generic operations. It does not branch on specific
format IDs.

## Generic creation

The caller discovers available formats and variants through the Writer. The
batch `peare_writer_add_files_to_ex()` call creates a new container and adds
all selected files, or updates an existing target and adds all selected files. A
failed batch is aborted. The older begin/add/finish functions remain available
for streaming clients.
`peare_writer_add_paths_to_ex()` also accepts folders and reports progress and cancellation.

```c
size_t peare_writer_create_format_count(void);
peare_writer_status peare_writer_get_create_format(
    size_t index, peare_writer_format *out_format);
size_t peare_writer_create_variant_count(const char *format_id_utf8);
peare_writer_status peare_writer_get_create_variant(
    const char *format_id_utf8, size_t index,
    peare_writer_variant *out_variant);
peare_writer_status peare_writer_get_create_security(
    const char *format_id_utf8, const char *variant_id_utf8,
    peare_writer_create_security *out_security);
peare_writer_status peare_writer_get_create_capabilities(
    const char *format_id_utf8, const char *variant_id_utf8,
    peare_writer_create_capabilities *out_capabilities);
const char *peare_writer_create_empty_extensions(const char *format_id_utf8);
peare_writer_status peare_writer_create_begin(
    peare_writer_handle writer, const char *format_id_utf8,
    const char *output_path_utf8);
peare_writer_status peare_writer_create_begin_variant(
    peare_writer_handle writer, const char *format_id_utf8,
    const char *variant_id_utf8, const char *output_path_utf8);
peare_writer_status peare_writer_add_files_to(
    peare_writer_handle writer, const char *target_path_utf8,
    const char *format_id_utf8, const char *variant_id_utf8,
    size_t target_index, const peare_writer_input_file *files,
    size_t file_count);
size_t peare_writer_create_filesystem_count(const char *format_id_utf8);
peare_writer_status peare_writer_get_create_filesystem(
    const char *format_id_utf8, size_t index,
    peare_writer_variant *out_filesystem);
peare_writer_status peare_writer_add_files_to_ex(
    peare_writer_handle writer, const char *target_path_utf8,
    const peare_writer_create_options *create_options, size_t target_index,
    const peare_writer_input_file *files, size_t file_count);
peare_writer_status peare_writer_add_paths_to_ex(
    peare_writer_handle writer, const char *target_path_utf8,
    const peare_writer_create_options *create_options, size_t target_index,
    const peare_writer_input_file *paths, size_t path_count,
    peare_writer_batch_callback progress, void *context);
peare_writer_status peare_writer_add_file(
    peare_writer_handle writer, const char *source_path_utf8,
    const char *entry_name_utf8);
peare_writer_status peare_writer_finish(peare_writer_handle writer);
```

The create backends include ZIP, GZIP, BZIP2, XZ, Zstandard, TAR, CPIO, ar,
WAD, Quake PAK, Nintendo DS NARC, UUencode, Intel HEX, standalone FAT, floppy images, disk images,
Debian packages, RPM packages, and XAR archives. They also include Unix compress,
LZMA-alone, Lzip, ISO 9660 Joliet and Level 1, TAR.GZ, TAR.BZ2, TAR.ZST, TAR.Z,
TAR.XZ, and TAR.LZMA.
The CPIO backend supports `newc`, CRC, `odc`, afio large ASCII, and binary
little- and big-endian variants. The ar backend supports GNU and BSD variants.
The WAD backend supports IWAD, PWAD, WAD2, and WAD3 variants. Doom lump names
are limited to eight printable ASCII characters; Quake WAD2 and Half-Life WAD3
lump names accept up to sixteen. WAD2/WAD3 updates preserve each untouched
lump's type and compression metadata. New and replaced lumps are stored without
compression, with type 0 for newly created lumps and the original type retained
for replacements. These are flat lump collections, so directory creation is
not applicable; file addition, empty lumps, replacement, rename, and deletion
are supported. WAD3 creation writes raw, untyped lumps; it does not encode or
validate GoldSrc miptex, palette, font, or decal payloads.

Quake PAK creation uses the `standard` variant and writes the `PACK` signature
with 64-byte directory records. It supports empty and populated creation,
directory-input creation, file addition, empty files, replacement, rename, and
deletion. Directory paths are implicit: creating an empty directory is not
applicable, while recursive input and directory-prefix rename or deletion
operate on their contained files. Empty source directories cannot be retained.
Paths must be safe printable ASCII and fit the 56-byte name field.

Nintendo DS NARC creation supports both the standard and alternate header
beginning. Names must round-trip through Shift-JIS. The Writer supports create,
add file, add empty file, add directory, replace, rename, and delete, including
recursive directory deletion. Updates rebuild the FNT and may change numeric
file IDs; applications that store file IDs externally must be checked after edits.

Format descriptors and their strings remain valid for the process lifetime.
The creation-capability query accepts a format and optional variant ID.
`PEARE_WRITER_CREATE_EMPTY_OUTPUT` permits batch creation with `files = NULL` and `file_count = 0`.
Archive and disk-image formats report this capability. Flat streams and Intel HEX require at least one input file.
`PEARE_WRITER_CREATE_EMPTY_NEEDS_EXTENSION` requires one of the suffixes returned by `peare_writer_create_empty_extensions()`.
The suffix list uses semicolon separators and static storage. Do not free it.
An empty list means no additional filename requirement. Unknown format IDs also return an empty list.
TAR and compressed TAR formats without a stored TAR member name require these hints for an empty output.
For example, an empty uncompressed TAR requires `.tar`. An empty BZIP2 TAR accepts `.tar.bz2`, `.tbz`, and the other reported aliases.
The batch rejects an invalid empty-output name before it writes. Nonempty archives retain normal content-based detection.
Empty GZIP TAR output stores its TAR member name in the GZIP header and does not require an outer filename hint.
Updates validate the decoded TAR and retain the wrapper when all its members are deleted.
Debian updates accept an empty `data.tar` member and preserve the package's other members.
RPM updates can add files when the original payload is empty, including after all previous files are deleted.
Updates reorder only per-file metadata arrays, not package scalars, dependency arrays, or shared dictionaries.
The [RPM tag reference](https://rpm.org/docs/latest/manual/tags.html) defines these groups.
Compressed zero-filled data without a TAR hint remains a flat stream.
Unknown IDs return `PEARE_WRITER_INVALID_ARGUMENT` and clear the capability mask.
Zero-input updates and nonzero input counts with a null input pointer remain invalid.
`PEARE_WRITER_CREATE_DIRECTORY_INPUT` permits recursive folder inputs through `peare_writer_add_paths_to_ex()`.
Flat formats without directory entries do not report this capability.

The security query returns creation capabilities for a format and optional variant.
Use `NULL` or an empty variant ID for the format default.
Unknown IDs return `PEARE_WRITER_INVALID_ARGUMENT` and clear the output fields.
The returned `method_name` string has static storage. Do not free it.

`PEARE_WRITER_CREATE_PASSWORD` indicates password-protected creation.
`PEARE_WRITER_CREATE_ENCRYPTED_NAMES` indicates that creation also encrypts entry names.
Currently, all 7z creation variants report both capabilities and use AES-256.
Other creation formats report zero security capabilities.

Set the password with `peare_writer_set_password()` before creation.
`NULL` clears the password; an empty non-null string requests an empty password.
An unsupported creation format returns `PEARE_WRITER_UNSUPPORTED_OPERATION` before it writes the output.
This rule also applies to batch creation and the legacy ZIP creation API.
The Writer never silently ignores a creation password.
For existing encrypted archives, the password supplies credentials for the update operation.
For example, RAR update credentials do not imply encrypted RAR creation support.

Floppy images support the 12 geometries in the Writer variant list. Raw disks
support MBR and GPT layouts. VHD, VDI, and VHDX support fixed and dynamic variants.
VMDK supports monolithic sparse, split sparse, monolithic flat, split flat, and
streamOptimized creation. Split extents have a 2 GiB maximum. A created
streamOptimized image uses a version 3 compressed extent. VHD, VHDX, VMDK, and raw MBR/GPT
creation supports FAT12, FAT16, FAT32, exFAT, NTFS, Ext2, Ext3, and Ext4.
NTFS volumes use the bundled NTFS-3G formatter on the staged image. Peare
checks each volume before it publishes the new disk. Floppy images use FAT12.

## WIM

WIM creation supports Store, XPRESS, and LZX compression. WIM updates support
single-part images with those methods. The Writer supports all six CUD actions
for files and directories. It preserves other images in a multi-image WIM,
retains named streams on existing entries, and verifies and rebuilds an existing
SHA-1 integrity table during updates.

Debian package creation writes version 2.0 `.deb` files with generated package
metadata and one control TAR plus one data TAR. The ABI offers 24 combinations
of raw, GZIP, XZ, or Zstandard control TAR and raw, GZIP, XZ, Zstandard, BZIP2,
or LZMA data TAR. The Writer also updates existing version 2.0 packages. It
preserves the control TAR and updates the data TAR with its original codec.

RPM creation writes unsigned RPM v3 packages with CPIO payloads. The ABI
offers uncompressed, GZIP, BZIP2, XZ, Zstandard, and LZMA-alone payloads. The
creation API accepts directories, including empty directories. It rejects
file/directory path conflicts before publication. File digests are encoded
once as hexadecimal text; non-regular entries have empty digest fields.
The [LSB package format](https://refspecs.linuxfoundation.org/LSB_3.1.0/LSB-Core-generic/LSB-Core-generic/pkgformat.html) defines these digest fields.
The Writer updates existing RPM v3/v4 packages with supported CPIO payloads. It
preserves package identity and updates file metadata and payload digests. It
rebuilds the RPM integrity header after each update. Updates remove the original
cryptographic signature tags. The resulting package is unsigned.

XAR creation and updates support files, directories, and preserved symbolic
links. File data uses Store, zlib, or BZIP2. The Writer writes a SHA-1
table-of-contents checksum and SHA-256 member checksums. Updates do not preserve
Apple package signatures or extended attributes.

ISO creation supports 2048-byte-sector Joliet and ISO 9660 Level 1 images. Both
variants support file and directory creation, file addition and replacement,
rename, and recursive delete. Updates preserve unchanged file data by copying
source extents and preserve the source image's Joliet or standard layout.
Joliet names use BMP Unicode and can contain up to 62 UTF-16 code units for
file names and 64 for directory names; its primary tree uses generated short
aliases. ISO 9660 Level 1 accepts ASCII 8.3 names, stores them uppercase, and
allows up to eight directory levels. Names outside these limits are rejected
rather than silently changed. Each file must fit in one 32-bit ISO extent. The
Writer does not update multi-extent files or raw Mode 2 images.

GZIP creation writes one RFC 1952 member per selected input file. The GZIP
stream is not an archive with independently editable entries.

TAR.GZ creation writes a USTAR archive in one RFC 1952 GZIP member. The Writer
can also update supported TAR.GZ and TGZ files. It validates each input member's
header, Deflate stream, CRC32, and uncompressed size before it accepts the
decompressed TAR data. Updates write one GZIP member and USTAR headers.

TAR.BZ2 creation writes a USTAR archive in one BZIP2 stream. The Writer can also
update supported TAR.BZ2, TBZ, and TBZ2 files. It validates each BZIP2 stream
before it accepts the decompressed TAR data. Updates write one BZIP2 stream and
USTAR headers. The Writer supports compression levels 1 to 9.

TAR.ZST creation writes a USTAR archive in one Zstandard frame. The Writer can
also update TAR.ZST, TZST, and TAR.ZSTD files. It validates each Zstandard frame
before it accepts the decompressed TAR data. Updates write one Zstandard frame
and USTAR headers. The Writer supports compression levels -5 through 22.

TAR.Z creation writes a USTAR archive in one Unix compress stream. The Writer
can also update TAR.Z and TAZ files. It validates the compressed stream and the
decompressed TAR before an update. The Writer supports block and non-block LZW
with code widths from 9 through 16 bits.

TAR.XZ creation writes a USTAR archive in one XZ stream. The Writer can also
update TAR.XZ and TXZ files. It validates the XZ stream and the decompressed TAR
before an update. The Writer supports no check, CRC32, CRC64, and SHA-256 checks.

TAR.LZMA creation writes a USTAR archive in one LZMA-alone stream. The Writer
can also update `.tar.lzma` files. It validates the compressed stream and
the decompressed TAR before an update. The Writer supports compression levels
1 through 9.

BZIP2 creation writes one compressed stream per selected input file. The output
uses concatenated BZIP2 streams and the selected block level from 1 to 9.

Zstandard creation writes one standard frame per selected input file. The output
uses concatenated frames and supports compression levels -5 through 22.

XZ creation writes one XZ stream per selected input file. The output uses
concatenated streams and supports no check, CRC32, CRC64, or SHA-256 checks.

LZMA-alone creation writes one stream for one selected input file and supports
compression levels 1 through 9.

Lzip creation writes one version 1 member for each selected input file. It uses
the standard LZMA properties, an end marker, CRC32, and the selected compression
level from 0 through 9. Multiple inputs form a concatenated Lzip stream.

Unix compress creation writes one `.Z` stream for one input file. It supports
block and non-block modes with code widths from 9 through 16 bits.

UUencode creation writes one block for each input file. It supports classic
and GNU Base64 bodies, with plain or Base64-encoded filenames. Update rewrites
all blocks and supports add, replace, rename, and delete. The flat format has
no directory entries.

Intel HEX creation writes one file per output. It writes data records, extended
linear addresses, checksums, and the end-of-file record. It supports 16-, 32-,
and 64-byte data records for input files up to the 32-bit address limit.

The ar Writer creates GNU long-name tables or BSD extended-name records. Ar
members are flat files, so the Writer does not create directory entries. Symbol
index records are not exposed as members; a rewritten archive omits them. Run
the platform `ranlib` tool when the archive must be used as a linkable library.

`peare_writer_add_files_to_ex()` uses one `peare_writer_create_options` value
for a new output. Set its format, variant, and filesystem IDs. Set the options
pointer to null when you update an existing target. The filesystem query returns
choices for disk images. The older `peare_writer_add_files_to()` entry point
remains available for clients that do not need a filesystem ID. Use the batch
API to create floppy images, raw disks, or new virtual disks.

Each input is a pair of UTF-8 source and entry paths:

```c
typedef struct peare_writer_input_file {
    const char *source_path_utf8;
    const char *entry_name_utf8;
} peare_writer_input_file;

typedef struct peare_writer_create_options {
    const char *format_id_utf8;
    const char *variant_id_utf8;
    const char *filesystem_id_utf8;
} peare_writer_create_options;
```

For a new archive or FAT image, pass its output path, format and variant IDs,
target index zero, and the complete input-file array. For a new virtual disk,
also pass a filesystem ID. For an existing container, set create options to
null and pass the selected target index. Each input gives a UTF-8 source path
and destination entry name. The call creates or updates the target and commits
it before it returns success.

### Folder inputs and cancellation

`peare_writer_add_paths_to_ex()` accepts the same input structure and creation options.
Each folder's entry name sets its path inside the output. Its children retain their relative paths, including empty folders.
Hidden files and directories are included. Symbolic links and directory junctions are rejected, including links in parent paths.
The destination cannot match an input or reside inside an input folder.
Duplicate entry paths and file-versus-directory conflicts return explicit errors.
Existing targets use their selected backend's directory support. Unsupported operations abort the transaction.

```c
typedef enum peare_writer_batch_phase {
    PEARE_WRITER_BATCH_SCANNING = 0,
    PEARE_WRITER_BATCH_WRITING,
    PEARE_WRITER_BATCH_FINALIZING
} peare_writer_batch_phase;

typedef int (*peare_writer_batch_callback)(
    void *context, peare_writer_batch_phase phase,
    const char *entry_name_utf8, size_t completed, size_t total);
```

The callback runs synchronously on the calling thread. It must not reenter the Writer handle or release its inputs.
The entry-name pointer remains valid only during the callback. Copy it if you need to retain it.
During scanning, `total` is zero because the final entry count is unknown.
During writing, `completed` counts entries processed before the current entry; `total` includes files and directories.
Before finalization, both counts equal the complete entry count and the entry name is empty.
Return nonzero to continue or zero to cancel. A null callback disables progress and cancellation.

Cancellation returns `PEARE_WRITER_CANCELLED` and aborts staged changes.
Callbacks occur between enumeration and entry operations, and immediately before finalization.
An active codec operation and finalization must return normally; the function does not interrupt them.
Callers must keep inputs and callback state alive until the function returns.

The batch checks source paths, types, sizes, and modification times before and after writes, then again before finalization.
These metadata checks detect many changes but do not provide an atomic source snapshot.
An enumeration error or detected source change aborts the transaction without publishing its result.
The older file-only batch functions do not expand folders or provide this callback.

## Generic update operations

The update ABI exposes create, update, rename, and delete operations. Reading
content remains the Opener's responsibility. Existing `add_*` functions remain
available for ABI compatibility. New clients should use the generic capability,
target, and update functions below.

```c
int peare_writer_can_add_files(const char *container_path_utf8);
size_t peare_writer_add_target_count(const char *container_path_utf8);
peare_writer_status peare_writer_get_add_target_name(
    const char *container_path_utf8, size_t target_index,
    char *name_buffer, size_t name_buffer_size);
peare_writer_status peare_writer_get_update_capabilities(
    const char *container_path_utf8, size_t target_index,
    peare_writer_update_capabilities *out_capabilities);
size_t peare_writer_update_target_count(const char *container_path_utf8);
peare_writer_status peare_writer_get_update_target_name(
    const char *container_path_utf8, size_t target_index,
    char *name_buffer, size_t name_buffer_size);
peare_writer_status peare_writer_update_begin(
    peare_writer_handle writer, const char *container_path_utf8);
peare_writer_status peare_writer_update_begin_target(
    peare_writer_handle writer, const char *container_path_utf8,
    size_t target_index);
peare_writer_status peare_writer_create_file(
    peare_writer_handle writer, const char *source_path_utf8,
    const char *entry_name_utf8);
peare_writer_status peare_writer_create_empty_file(
    peare_writer_handle writer, const char *entry_name_utf8);
peare_writer_status peare_writer_create_directory(
    peare_writer_handle writer, const char *entry_name_utf8);
peare_writer_status peare_writer_replace_file(
    peare_writer_handle writer, const char *source_path_utf8,
    const char *entry_name_utf8);
peare_writer_status peare_writer_replace_entry_by_id(
    peare_writer_handle writer, const char *source_path_utf8,
    const char *entry_name_utf8, int64_t entry_id);
peare_writer_status peare_writer_rename_entry(
    peare_writer_handle writer, const char *entry_name_utf8,
    const char *new_entry_name_utf8);
peare_writer_status peare_writer_rename_entry_by_id(
    peare_writer_handle writer, const char *entry_name_utf8,
    const char *new_entry_name_utf8, int64_t entry_id);
peare_writer_status peare_writer_delete_entry(
    peare_writer_handle writer, const char *entry_name_utf8, int recursive);
peare_writer_status peare_writer_delete_entry_by_id(
    peare_writer_handle writer, const char *entry_name_utf8,
    int recursive, int64_t entry_id);
peare_writer_status peare_writer_add_files_begin(
    peare_writer_handle writer, const char *container_path_utf8);
peare_writer_status peare_writer_add_files_begin_target(
    peare_writer_handle writer, const char *container_path_utf8,
    size_t target_index);
peare_writer_status peare_writer_add_file(
    peare_writer_handle writer, const char *source_path_utf8,
    const char *entry_name_utf8);
peare_writer_status peare_writer_update_finish(peare_writer_handle writer);
```

On Windows, target discovery checks for a sibling `.peare-journal`. If it
contains a valid interrupted transaction, Peare restores the original image
before it scans for targets. A malformed or mismatched journal produces no
writable targets and remains in place. Discovery does not write to the image
when no journal exists. New journals store a SHA-256 checksum for each backup
range. Recovery also accepts legacy `PEAREJ01` journals, which have no range
checksums.

Use `peare_writer_visit_update_targets()` to inspect a source in read-only
mode. The function reports each target index, name, and capability mask.
It does not recover an interrupted disk journal. A disk with a pending journal
reports no writable targets in this mode.

Use `peare_writer_get_update_target_disk_offset()` to match a disk target to its
partition in the Opener. The offset is in bytes from the start of the logical
disk. Archive targets return `PEARE_WRITER_UNSUPPORTED_OPERATION`.

Use `peare_writer_visit_update_files()` to identify the source files for a
disposable copy. It reports the primary path first, then the companion paths
for supported split VMDK and RAR sets. Pass the archive password when required.
The path and name strings in these callbacks remain valid only during the call.
Return zero from a callback to stop the visit.

`peare_writer_get_update_capabilities()` returns a bit mask of operations
supported for the selected target. The current bits are `CREATE_FILE`,
`CREATE_EMPTY_FILE`, `CREATE_DIRECTORY`, `UPDATE_FILE`, `RENAME_ENTRY`, and
`DELETE_ENTRY`. Clients must call only operations reported by this function.
An unsupported operation returns `PEARE_WRITER_UNSUPPORTED_OPERATION` and does
not abort the active update. `recursive` must be zero or one; it controls whether
deleting a directory may also delete its contents.

For a container with no selectable volume, the update target count is one and
its name is `Archive`. Disk-image targets use the discovered volume names. The
legacy add-target functions remain available for existing clients.

ISO Joliet targets report all six CUD capabilities. The update path rebuilds
the Joliet and primary directory trees and copies unchanged file extents. It
preserves unchanged file payloads without loading them into memory.

ZIP update targets report all six CUD capabilities. ZIP replacement writes a
new member and removes the previous member from the central directory. Rename
preserves the compressed member data and updates its local and central records.
Deleting a directory requires `recursive` when it contains entries. ZIP archive
creation accepts generic file, empty-file, and directory creation.

TAR targets report all six CUD capabilities. TAR updates can create regular
files and directories, replace files, rename files and directory subtrees, and
delete files or directories. A non-empty directory requires recursive delete.
All supported CPIO variants report all six CUD capabilities. They support regular
files, empty files, directories, file replacement, entry rename, and file or
recursive directory deletion. Updates retain the source variant and preserve existing
special entries and opaque trailing data.
IWAD and PWAD targets report create-file, create-empty-file, update-file, rename,
and delete capabilities. Doom WAD has no directory entries. Lump names are limited
to 1-8 printable ASCII characters. The `*_entry_by_id()` operations target one
directory record, so repeated lump names remain individually editable. Name-only
operations reject ambiguous lump names.
Supported FAT image targets report all six CUD capabilities. They support
regular files and directories, file replacement, entry rename, and file or
recursive directory deletion. The legacy `peare_writer_can_add_files()` is
equivalent to checking whether a target reports `CREATE_FILE`.

Supported exFAT targets report all six CUD capabilities. They support regular
files and directories, file replacement, entry rename, and file or recursive
directory deletion. Tests cover raw images and VHD, VHDX, and VMDK wrappers.

Supported NTFS targets report all six CUD capabilities. They support regular
files and directories, file replacement, entry rename, and file or recursive
directory deletion. The backend uses the bundled NTFS-3G library. Current real
sample coverage uses a Lumia NTFS volume in a VHDX copy and an InTouch NTFS
volume in a VHD copy. The tests check each final Opener root snapshot and source
image hash. They do not cover all NTFS versions, compressed or encrypted data,
reparse points, hard links, or alternate data streams. This coverage does not
establish production readiness.

Updates are transactional: the original path is replaced only when
`peare_writer_update_finish()` succeeds. The generic `peare_writer_finish()`
also finishes create operations.

The ZIP backend reads and updates ZIP64 end records and per-entry ZIP64 extra
fields. It stages updates separately, then commits the completed archive through
an atomic replacement. It preserves untouched members and central records.
Rename copies compressed member bytes without recompression and updates local and
central records. Replace appends a new member and removes the old record. Delete
removes entries from the central directory; recursive directory deletion also
removes all members below that path. Existing archive comments remain. Updates
preserve the compressed data and method of untouched members. New archives use
the selected Store, Deflate, BZip2, LZMA, XZ, Zstandard, or PPMd method. New members in existing ZIP
archives use Deflate. New ZIP64 records are written when required. Multi-disk
archives and unsafe new entry names are rejected.

The TAR backend writes USTAR regular-file and directory entries. It creates a
new archive or updates an existing archive. Updates preserve untouched payload
bytes, rewrite USTAR headers for renamed entries, and publish the staged archive
only after all selected changes succeed. Multi-disk archives, GNU base-256
numeric fields, and names that do not fit USTAR are not supported for new or
renamed entries.

Non-empty TAR updates require valid USTAR or V7 headers and two zero end
blocks. An empty TAR has no signature. The API accepts one only when its file
name ends in `.tar` and its size is 10 KiB or less.

The FAT backend creates and updates regular files and directories in FAT12,
FAT16, and FAT32 volumes. It supports file replacement, file and directory
rename, and file or recursive directory deletion.
The NTFS backend provides the same CUD operations for supported regular files
and directories. The backend stages all changes before it commits the disk
image. Real-sample tests cover Lumia VHDX and InTouch VHD copies.
The create API can make fixed or dynamic VHD, VDI, and VHDX disks. It can also make
monolithic sparse and split sparse VMDK disks. A new split sparse VMDK uses one
external extent, limited to 2 GiB. It formats each new disk with FAT12, FAT16,
FAT32, exFAT, NTFS, or Ext2/3/4 and adds the selected files before publication.
It supports standalone images, fixed VHD, and standalone dynamic Type 3 VHD.
It also supports fixed and dynamic VDI 0.2 and 1.1 images, plus fixed and
dynamic VHDX images. VDI differencing and undo images are not supported because
they require a parent image.
Supported VMDK layouts include standalone monolithicSparse and
`twoGbMaxExtentSparse` extents with versions 1 and 2, plus monolithicFlat and
`twoGbMaxExtentFlat` extents.
Standalone version 3 `streamOptimized` VMDKs are also supported.
The Writer converts an updated streamOptimized disk to version 1
`monolithicSparse` with redundant grain directories before publication.
Version 2 zeroed-grain entries read as zero and can receive allocated data.

Dynamic VHD, VDI, VHDX, and VMDK images can contain supported file systems in MBR or GPT
layouts. GPT headers and partition tables must pass checksum, geometry, and
copy-consistency checks. The Writer rejects malformed or overlapping MBR
entries and extended partitions.

Raw images and fixed VHD images can contain standalone FAT, exFAT, or NTFS
volumes, or validated MBR and GPT disks. The caller must select a target when
the disk contains more than one supported volume. The GUI lists the discovered
targets.

FAT32 volumes with mirroring disabled use the FAT selected by `BPB_ExtFlags`.
The Writer rejects invalid active-FAT indices and reserved flag bits.
Before exposing a target and again before staging, it compares mirrored FAT
copies in bounded chunks. It does not expose targets with different copies and
rejects changes detected before staging. Target discovery does not scan FAT
payloads.

The 1.84 MiB OS/2 XDF floppy is a validated exception. XDF stores an 8-sector
compatibility image in the area that a standard FAT12 layout treats as the
second FAT. The Writer updates only the primary FAT and checks that the full
compatibility area is unchanged before it publishes the staged image. Other
XDF geometries are not supported.

VMDK updates validate embedded or external descriptors, both grain directories,
and separate redundant grain-table copies. The directories cannot point to the
same grain table. The Writer rejects images without redundant directories or
with missing grain-table pointers.

The Writer changes existing grains only in the staged copy. It appends new
grains and updates both grain-table copies. It treats zero GTEs in present
tables as unallocated. It rejects parent disks, `VMFS` extents, and unsupported
compressed VMDK variants. It also rejects split sparse extents without valid
redundant grain metadata.

File-backed `monolithicFlat` and `twoGbMaxExtentFlat` descriptors with `RW FLAT`
extents are supported. Nonzero flat-file sector offsets are supported too.
The Writer rejects device-backed extents, mixed flat and sparse layouts, and
read-only or inaccessible extents.

Flat and sparse split updates stage copies of changed extents. The Writer
switches the descriptor only after validation. It retains the original extents.
For flat updates, it copies each complete backing file before it changes the
descriptor reference.

The Writer flushes changed extent data and the staged file-system image before
publication. It flushes VMDK descriptors after their referenced extents.
POSIX builds also sync the containing directory before they switch the
descriptor. Windows does not request write-through for the atomic rename.
Power loss can therefore lose the namespace update on Windows.

Peare serializes FAT updates with an interprocess `.peare-fat.lock`.
Split VMDK updates also use a transaction lock. They refuse to commit if a
VMware `.lck` file appears during the update.

FAT updates hold a write guard on the source while staging and applying changes.
They check the source digest while the guard is active. They check it again
before atomic replacement.
On Windows, the guard blocks write handles but permits readers.
The Writer releases it just before replacement because Windows cannot replace
an open source file. On POSIX, the guard coordinates cooperating writers only.
External programs must not change the image during the final commit window.

Peare does not remove stale `.peare.lock` or `.peare-fat.lock` files.
Inspect a stale lock before you remove it.

Dynamic VHD updates append allocated blocks and refresh the BAT and footer in
the staged copy. Block sizes must be powers of two from 64 KiB to 64 MiB.
The BAT cannot have more than 1,000,000 entries. The Writer rejects
differencing Type 4 VHDs.

VHDX region-table copies must match and pass checksum and structure checks.
The Writer checks GPT copies independently.
Partition identity, geometry, and names must match. Attributes can differ.
VHDX logical sectors can be 512 or 4096 bytes.
The Writer supports MBR and GPT partition addressing.
It rejects images that need log replay, use differencing, or have other sector
geometry.

The Writer creates missing parent directories and supports UTF-8 long names.
It validates fixed VHD footer metadata and preserves it byte-for-byte.
It formats new disks with FAT12, FAT16, FAT32, exFAT 1.0, NTFS, Ext2/3/4,
and JFS1 version 1 with an inline log. It can update existing JFS1 version 1
and version 2 volumes through the public CUD API. Version 2 uses an external
journal; creating a new version 2 filesystem and its journal as a paired output
is not supported. It creates and updates fixed and dynamic VDI 0.2 and 1.1
images. VDI differencing and undo images, XFS, Btrfs, and QCOW images are not
writable.

FAT updates are staged as a complete temporary copy. Peare validates and edits
that copy, checks that the source image has not changed, then commits the new
image through an atomic replacement. An aborted or failed operation leaves the
original image unchanged. This staging requires temporary storage at least as
large as the image, in addition to space for the replacement during commit.
FatFs R0.16 is included under its accompanying permissive license.

NTFS updates write a rollback journal before they change the source image.
Peare flushes committed image ranges before it marks the journal complete.
On the next open, Peare restores an incomplete update before it exposes a target.

## RAR

The Writer can create and update RAR4, RAR5, and RAR7 archives. It supports all
CUD operations for all three archive versions and all six compression levels.
RAR5 and RAR7 use the RAR5 archive layout with algorithm versions 0 and 1.

The Writer rebuilds recovery records after CUD updates for RAR4, RAR5, and RAR7.
It supports multi-volume updates for RAR4, RAR5, and RAR7 archives.

## ZIP

The ZIP-specific API can create a new archive transactionally. The destination
is replaced only after its finish call succeeds. An abandoned active writer is
cancelled by `peare_writer_destroy()` or `peare_writer_abort()`.

New entries use UTF-8 names and the selected ZIP Store, Deflate, BZip2, LZMA, XZ, Zstandard, or PPMd method. File
input is streamed. The Writer does not need to hold an entire file in memory.
New entries use ZIP32 size fields when possible.
ZIP64 fields store offsets and archive records when required.

Entry names use `/` separators. Absolute paths, drive-prefixed paths, `.` and
`..` path segments, empty names, and duplicate normalized names are rejected.
Directory names receive a trailing `/` automatically.

## ZIP-specific exports

```c
peare_writer_status peare_writer_create(peare_writer_handle *out_writer);
void peare_writer_destroy(peare_writer_handle writer);

peare_writer_status peare_writer_zip_begin(
    peare_writer_handle writer, const char *output_path_utf8);
peare_writer_status peare_writer_zip_add_directory(
    peare_writer_handle writer, const char *entry_name_utf8);
peare_writer_status peare_writer_zip_add_buffer(
    peare_writer_handle writer, const char *entry_name_utf8,
    const uint8_t *bytes, size_t length);
peare_writer_status peare_writer_zip_add_file(
    peare_writer_handle writer, const char *source_path_utf8,
    const char *entry_name_utf8);
peare_writer_status peare_writer_zip_finish(peare_writer_handle writer);
void peare_writer_abort(peare_writer_handle writer);
const char *peare_writer_last_error(peare_writer_handle writer);
const char *peare_writer_status_message(peare_writer_status status);
```

`peare_writer_last_error()` returns a handle-owned UTF-8 message, valid until the
next Writer API call on that handle. Status messages are static strings.

## Lifetime

```c
peare_writer_handle writer = NULL;
peare_writer_status status = peare_writer_create(&writer);
if (status == PEARE_WRITER_OK)
    status = peare_writer_zip_begin(writer, "output.zip");
if (status == PEARE_WRITER_OK)
    status = peare_writer_zip_add_file(writer, "input.txt", "folder/input.txt");
if (status == PEARE_WRITER_OK)
    status = peare_writer_zip_finish(writer);
if (status != PEARE_WRITER_OK)
    peare_writer_abort(writer);
peare_writer_destroy(writer);
```

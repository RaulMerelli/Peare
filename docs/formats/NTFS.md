# NTFS

Peare opens NTFS volumes through the Opener C ABI. Directory listings include
regular files and named `$DATA` streams. Stream resources use the path form
`file:stream`; `file:stream:$DATA` is accepted too. The unnamed default stream
keeps its ordinary file name and payload. Named streams on directories are
listed as file-like resources.

The reader parses the NTFS boot parameter block, MFT records, update-sequence
fixups, resident and non-resident attributes, attribute lists, directory
indexes, sparse runs, and LZNT1-compressed data. Named `$DATA` attributes are
opened by their attribute name; other named attribute types are not exposed as
file streams. Security descriptors and access-control semantics are not
interpreted.

The DFTT NTFS keyword-search image verifies resident and non-resident streams
on files and directories through the public C ABI. Its `$VOLUME_INFORMATION`
attribute identifies the volume as NTFS 3.1, so it does not validate NTFS 1.0
or 1.1 volumes. Historical references associate named streams with NTFS 1.1,
while Microsoft's NT 3.1/3.5 API documentation establishes OS-level stream
availability without identifying the on-disk NTFS revision. Version-specific
early-volume compatibility therefore remains unverified until a version-
identified fixture is available.

See [NTFS fixture provenance](../../tests/formats/ntfs/fixtures/README.md),
[Microsoft's NTFS stream specification](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-fscc/c54dec26-1551-4d3a-a0ea-4fa40f848eb3),
and [Microsoft KB 105763](https://ftp.zx.net.nz/pub/Patches/ftp.microsoft.com/MISC/KB/en-us/105/763.HTM).

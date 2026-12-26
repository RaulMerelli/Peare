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
identifies NTFS 3.1. Additional local-only ABI tests verify a volume identified
as NTFS 1.1 and one identified as NTFS 1.2, including directory enumeration and
reading `256COLOR.BMP`. These images contain operating-system data and are not
committed because redistribution rights are not established. The v1.2 image's
source provenance is unknown; its embedded version is evidence for NTFS 1.2,
not evidence of a particular Windows release.

The 2026 Grub4DOS investigation reports that NTFS 1.0 can use an MFT LCN of
zero, USA offset `0x2A`, first-attribute offset `0x30`, and a resident-only
root `$INDEX_ROOT`. It is a useful lead, not a primary specification, and its
dump is not available here. The local v1.1 and v1.2 volumes both use USA offset
`0x2A` and first-attribute offset `0x30`; both root records contain `$I30`
`$INDEX_ROOT`, `$INDEX_ALLOCATION`, and `$BITMAP`. This contradicts the
investigation's table for later record-header offsets, so those offsets are
not treated as a general v1.x rule. The current bootstrap reads record 0 at
`MFT LCN * clusterSize`. An authentic empty NTFS 1.0 volume created by the
Windows NT 3.1 beta formatter reports MFT LCN 16 and opens through the public C
ABI; its empty root directory enumerates successfully. This verifies that
sample's NTFS 1.0 bootstrap and empty-root path, but not file reads from an
NTFS 1.0 volume or the reported LCN-zero layout. The v1.0 image is local-only
and is not committed.

Microsoft's published file-record header definition explicitly applies only to
NTFS 3.0 and 3.1; it cannot establish the NTFS 1.x record layout. The libfsntfs
project likewise lists versions 1.0 and 1.1 as unsupported and calls for test
images of those versions. The locally generated v1.0 and v1.1 volumes are not
committed because they derive from operating-system setup media and their
redistribution rights are not established.

See [NTFS fixture provenance](../../tests/formats/ntfs/fixtures/README.md),
[Microsoft's NTFS stream specification](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-fscc/c54dec26-1551-4d3a-a0ea-4fa40f848eb3),
and [Microsoft's file-record header definition](https://learn.microsoft.com/en-us/windows/win32/devnotes/file-record-segment-header),
which is scoped to NTFS 3.0/3.1. See also the [libfsntfs version notes](https://github.com/libyal/libfsntfs/blob/main/documentation/New%20Technologies%20File%20System%20%28NTFS%29.asciidoc),
and [Microsoft KB 105763](https://ftp.zx.net.nz/pub/Patches/ftp.microsoft.com/MISC/KB/en-us/105/763.HTM).
The [Grub4DOS NTFS 1.0 investigation](https://github.com/chenall/grub4dos/pull/461)
and its [layout report](https://habr.com/en/articles/1115286/) are secondary
references, not primary specifications.

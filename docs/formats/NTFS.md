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

NTFS 1.1 added named streams, which the reader previously parsed but did not
expose. The DFTT NTFS keyword-search image verifies resident and
non-resident streams on files and directories through the public C ABI. DFTT
does not identify the image's NTFS volume version, so this fixture does not
independently validate NTFS 1.0 or 1.1 volumes. Their historical compatibility
claim is limited to the common structures the reader parses; an authentic
version-identified early volume remains needed for version-specific validation.

See [NTFS fixture provenance](../../tests/formats/ntfs/fixtures/README.md) and
[Microsoft's NTFS stream specification](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-fscc/c54dec26-1551-4d3a-a0ea-4fa40f848eb3).

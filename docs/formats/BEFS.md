# BeFS

BeFS is the BeOS Be File System, also called OpenBFS in Haiku. It is distinct
from UnixWare/System V BFS. BeFS stores its superblock at byte 512 on the usual
little-endian layout; the Haiku implementation also recognizes a big-endian
PowerPC layout with the superblock at byte 0. Directory contents are B+ trees,
and file data is addressed by direct, indirect, and double-indirect block runs.

## Reader coverage

Peare detects BeFS from the superblock and exposes one directory level at a
time through the normal filesystem module and public C ABI. Regular file data
is read lazily from its data stream. Short symlink targets are exposed as their
stored target bytes; long symlinks use the normal data-stream mapping.

The checked-in Aaru test corpus samples are BeOS R3.1, R4.5, and R5 x86 images
with 1 KiB blocks. The reader also parses 2, 4, and 8 KiB block sizes and the
big-endian offset-zero superblock layout, but those variants do not yet have a
committed independent fixture and are not claimed as sample-verified.

Extended attributes, attribute indexes, live queries, journal replay, recovery
of deleted files, and filesystem consistency checking are not exposed. The
reader does not repair or modify the image.

## Evidence

Fixture origin, generation evidence, and SHA-256 values are recorded in the
[fixture README](../../tests/formats/befs/fixtures/README.md) and
[sample provenance index](../testing/SAMPLE_PROVENANCE.md). The reader is based
on the published Haiku BeFS structures and behavior; no Haiku source is
integrated into Peare. References:

- [Haiku BeFS disk structures](https://raw.githubusercontent.com/haiku/haiku/master/src/add-ons/kernel/file_systems/bfs/bfs.h)
- [Haiku BeFS superblock validation and identification](https://raw.githubusercontent.com/haiku/haiku/master/src/add-ons/kernel/file_systems/bfs/Volume.cpp)
- [Aaru filesystem test corpus](https://github.com/aaru-dps/Filesystems/tree/devel/Be%20File%20System)

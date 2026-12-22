# System V BFS

The Opener reads the flat System V Boot File System used by UnixWare for
`/stand`. This is not the BeOS file system or the z/VM Byte File System.
Volumes use 512-byte blocks, 64-byte inodes and 14-byte directory names.
Regular files are exposed as positioned, lazy byte stores. Hard links are
listed under their stored names. There are no subdirectories or symlinks.
Peare does not write this filesystem.

The reader checks the superblock, inode bounds, directory records and file
extents. Both byte orders are recognized; the independent samples verified so
far are little-endian. It does not repair or replay an interrupted compaction.
An invalid root directory is reported as an open failure, not an empty volume.

The public ABI tests cover an independent empty image and nested opening. The
optional populated-image test uses an external sample and an independent
FsRover extraction manifest. See the [fixture notes](../../tests/formats/sysv-bfs/fixtures/README.md).

# JFFS

The Opener reads standalone JFFS version 1 flash images in either byte order.
Detection validates the raw inode magic and checksum. The reader reconstructs
names and file ranges from inode versions, including deletions, renames and
insertions or removals of data. Symlinks expose their stored target bytes.
JFFS2 is a separate format with a different reader.

The reader checks data checksums when a file is read. It does not expose
device numbers as ordinary file payloads or provide a writer.

The fixtures were generated with the historical mtd-utils 1.0.0
[`mkfs.jffs`](https://github.com/sigma-star/mtd-utils/tree/v1.0.0).
See [fixture provenance](../../tests/formats/jffs/fixtures/README.md).
The fixtures verify initial filesystem images in both byte orders. Journal
mutations and special nodes still need independent sample coverage.

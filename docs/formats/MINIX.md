# MINIX File System

The Opener reads standalone MINIX V1, V2 and V3 volumes, including nested
images. Detection uses the superblock at byte 1024, not the file extension.
V1/V2 have 14- or 30-byte names; V3 has 60-byte names and a block size field.
Both byte orders are recognized. Directory enumeration and file reads are lazy.

The reader follows direct and indirect zone pointers, including V2/V3 triple
indirection, and returns zeroes for unallocated zones. Symbolic links are
exposed as their stored target bytes, not followed. Device nodes and other
special entries are listed without treating their zone fields as file data.
Invalid pointers and truncated data stop reads rather than producing fake data.
This is a read-only filesystem; no Writer is declared.

Independent little-endian fixtures cover all five magic values, 1024- and
4096-byte V3 blocks, nested images, shifted zones, and V1/V2/V3 indirect
file data. The 4096-byte fixture covers direct and single-indirect data.
Big-endian images and triple-indirect files lack independent fixtures.
See [fixture provenance](../../tests/formats/minix/README.md).

Layout references: [Linux MINIX definitions](https://github.com/torvalds/linux/blob/master/include/uapi/linux/minix_fs.h)
and [MINIX MFS](https://github.com/Stichting-MINIX-Research-Foundation/minix/tree/master/minix/fs/mfs).

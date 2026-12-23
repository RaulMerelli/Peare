# Apple Sparsebundle Reader

The Opener reads unencrypted version 1 sparsebundle directories. Open the
directory itself, not `Info.plist` or a band. Detection uses the plist type
and directory layout, not the directory suffix. The GUI also recognizes bundles
when opening a folder or activating a directory entry.

`Info.plist` supplies the logical disk size and band size in bytes. Files in
`bands` are named by hexadecimal band index. Missing bands and the unwritten
tail of short bands read as zero. Reads cross band boundaries without expanding
the whole disk. Existing bands that cannot be read fail the read. Partition
tables and filesystems use the normal disk and nested resource paths.

The reader accepts XML plists, not binary plists. Encrypted bundles, backing
store versions other than 1, and recovery from `Info.bckup` are not supported.
`Info.bckup` is not used to silently replace invalid metadata. A bundle inside
an archive must be extracted as a directory before opening. Single-file
`.sparseimage` and ASIF are separate formats.

The public ABI tests use three independently generated bundles with MINIX,
Amiga RDB and BSD/UFS2 source disks. They compare logical disk bytes, boundary
and sparse reads, nested file payloads, and source-file reporting. GUI tests
run offscreen. See the [fixture notes](../../tests/formats/sparsebundle/README.md).

References: [libmodi format notes](https://github.com/libyal/libmodi/blob/main/documentation/Mac%20OS%20disk%20image%20types.asciidoc#4-sparse-bundle-disk-image-sparsebundle-format)
and [rhfs](https://github.com/vasi/rhfs), used as an independent fixture tool.

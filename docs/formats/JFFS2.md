# JFFS2

The Opener reads standalone little- and big-endian JFFS2 flash images.
Detection checks the node header CRC rather than the filename. The reader
reconstructs the latest directory entries and inode fragments, including
deletions, overwrites, truncation and sparse regions. File data is decoded
on demand; symlinks expose their stored target bytes without following them.

The reader handles uncompressed, zero, copy, RTIME, zlib, LZO and historical
Rubin encodings. Extended attributes are not exposed as files. Unknown
incompatible nodes and damaged node checksums are reported as errors.
This is a read-only implementation; no JFFS2 writer is provided.

Fixtures generated with mtd-utils 2.3.0 cover both byte orders, RTIME, zlib,
LZO, uncompressed data, device nodes and incremental images. Their provenance is recorded in
[the fixture README](../../tests/formats/jffs2/fixtures/README.md).
Historical Rubin has no independent fixture coverage yet.

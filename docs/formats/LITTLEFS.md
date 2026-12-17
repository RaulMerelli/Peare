# LittleFS

Peare opens standalone LittleFS block images with on-disk versions 1.1, 2.0 and
2.1. Detection uses the superblock, not a filename extension. The block size
and count come from the image. Directories are listed on demand, and file
contents are read from inline data or CTZ block chains as needed.

The reader checks metadata commit CRCs and selects the newest valid block in
each metadata pair. It follows split directories and accounts for pending
rename state. Images must expose the LittleFS blocks directly; Peare does not
remove a device-specific flash translation or partition wrapper.

The independent fixtures cover three disk versions, several block geometries,
nested and multi-block files, split directories, updates, an interrupted rename
and an erased primary metadata block. See [fixture provenance](../../tests/formats/littlefs/fixtures/README.md).
The format references are the [LittleFS v1 specification](https://github.com/littlefs-project/littlefs/blob/v1.7.2/SPEC.md)
and the [v2 specification](https://github.com/littlefs-project/littlefs/blob/master/SPEC.md).

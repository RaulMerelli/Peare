# EROFS

The Opener reads EROFS filesystem images by their superblock, not their suffix.
It lists directories on demand and reads file data on demand. Symlinks expose
their stored target bytes; they are not followed. Special nodes are listed as
special entries. Extended attributes are not exposed as files.

The reader handles compact and extended inodes, flat and inline data,
chunk-based files, 48-bit addresses, compressed indexes and extent records,
packed fragments, compressed tails, deduplicated extents and metadata boxes.
The supported compression algorithms are LZ4, MicroLZMA, DEFLATE and Zstandard.
Legacy LZ4 padding is also handled.

For a multi-device image, pass the primary image followed by its external
devices in device-table order to the Opener's `open_parts` C ABI. An image
opened without a required device can be listed, but reads from that device
fail. The reader does not discover device files by name.

EROFS is read-only here. Filesystem checksums and signatures are not verified;
opening an image does not establish its integrity. Unknown incompatible
superblock features are rejected. The reader is not a filesystem repair tool.

The [fixture record](../../tests/formats/erofs/fixtures/README.md) lists the
independent `mkfs.erofs` inputs and options. ABI tests compare file hashes with
the original input bytes and cover nested and multi-device images.

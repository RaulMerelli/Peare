# CramFS

The Opener reads CramFS images in little-endian and big-endian order. It
supports standard and shifted root directories, 512-byte boot padding, and
validated standalone images inside 64-byte and 512-byte vendor prefixes.
Directories are enumerated on demand.

File data is read in 4096-byte blocks. Standard zlib blocks, explicit holes,
extended uncompressed blocks, and direct block pointers are supported. Symbolic
links are exposed as their stored target bytes. Device nodes, FIFOs, and sockets
are listed as special entries without a file payload. CramFS is read-only;
Peare does not provide a CramFS Writer.

Unknown incompatible feature flags and invalid offsets are rejected. The
reader does not verify the filesystem-wide CRC. The on-disk block size is
assumed to be the standard 4096 bytes; nonstandard builds using a different
page size are not covered.

The public ABI tests use independently generated fixtures for both byte orders,
boot padding, shifted roots, holes, uncompressed blocks, and direct XIP blocks.
See the [fixture notes](../../tests/formats/cramfs/fixtures/README.md) for
provenance and the optional [vendor sample checks](../../tests/formats/cramfs/README.md).

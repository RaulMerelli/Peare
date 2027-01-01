# Apple DMG Reader

Peare reads single-file UDIF version 4 images with XML or binary property lists
and version 1 `mish`/BLKX tables. Each BLKX map is exposed as a nested disk range,
so normal Opener dispatch can inspect its partition table and filesystem.
CRC32 checksums on the data fork, master table, and BLKX uncompressed payload
runs are verified. The BLKX checksum excludes zero-fill and ignored runs.

Supported BLKX run types are zero-fill (`0`), raw (`1`), ignored/zeroed (`2`),
ADC (`0x80000004`), zlib (`0x80000005`), BZip2 (`0x80000006`), LZFSE
(`0x80000007`), and LZMA/XZ (`0x80000008`). `0x7ffffffe` comments and
`0xffffffff` terminators are structural entries and do not produce disk bytes.
Apple-generated fixture coverage verifies raw, zlib, BZip2, XZ, and LZFSE
payloads through nested partition/filesystem dispatch. The LZFSE fixture
contains `bvxn` and `bvx2` blocks. ADC has a real UDCO sample and nested HFS+
goldens; LZFSE `bvx1` has an implementation path but no independent valid
fixture in this repository.

Current limits are explicit:

- Multi-segment UDIF sets are not assembled.
- Binary property-list parsing is implemented, but has no independent UDIF
  fixture in the repository and is not included in the verified compatibility
  claim.
- Checksums other than the supported CRC32 form are rejected.
- Detection requires the UDIF trailer; raw disk images without a trailer are
  not distinguishable from ordinary disk data by content alone.

The committed fixtures include a synthetic UDIF v4 image produced
independently by pydmg 0.1.3 from project-owned text files and Apple hdiutil
images made from a separately licensed FAT12 fixture. They exercise BLKX run
codecs, partition mapping, nested FAT dispatch, and exact partition/file
payloads through the public Opener C ABI. Fixture origins, producers, settings,
and hashes are recorded in `tests/formats/dmg/fixtures/README.md`.

These are reader-format capabilities, not a claim that every Apple disk-image
variant or integrity mode is supported.

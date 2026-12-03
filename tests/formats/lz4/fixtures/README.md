# LZ4 Stream Fixtures

- `linked-checksummed.lz4` was produced with Python `lz4` 4.4.4, using the
  upstream LZ4 frame encoder with linked blocks, 64 KiB block size, content
  size, block checksums, and content checksum. Its input was the project-owned
  `src/opener/modules/ModuleFormat.cpp` as it existed when the fixture was
  created.
- `independent.lz4` was produced with Python `lz4` 4.4.4 using independent
  256 KiB blocks, without optional checksums or a stored content size. Its input
  was `src/opener/modules/ModuleFactory.cpp`.
- `block-size-1m.lz4` and `block-size-4m.lz4` were produced from the same source
  with Python `lz4` 4.4.4 `LZ4FrameCompressor`, using independent blocks of the
  requested size and both checksums. These fixtures ensure the descriptor
  preserves the 1 MiB and 4 MiB block-size codes.
- `uncompressed-block.lz4` was produced with Python `lz4` 4.4.4 from the
  existing `tests/abi_fonts/fixtures/spleen-12x24.woff2` fixture. It contains an
  uncompressed data block and has both block and content checksums enabled.
- `concatenated.lz4` contains two independently encoded standard frames joined
  in sequence. Python `lz4` 4.4.4 produced the frames from the project-owned
  `README.md` and `src/common/compression/UnixCompress.cpp`; the frames use
  different block and checksum settings.
- `legacy.lz4` was produced from `src/common/compression/UnixCompress.cpp`
  with the official LZ4 CLI 1.10.0 (`lz4 -l`). The CLI source is upstream tag
  `v1.10.0`, commit `ebb370ca83af193212df4dcbadcc5d87bc0de2f0`.
- `nested-lz4.zip` was produced with .NET `System.IO.Compression.ZipArchive`
  (runtime 10.0.14). It stores `linked-checksummed.lz4` without modifying it.

The ABI tests compare decoded size and SHA-256 values. The files are generated
with independent encoders and project-owned inputs.

| Fixture | Bytes | SHA-256 |
|---|---:|---|
| `linked-checksummed.lz4` | 34916 | `e9a68838aff0cf3868ed1a031a3101ca759249b45f216baf1c547b179d29b8eb` |
| `independent.lz4` | 14208 | `e7b07429479f76a4c48efb97622e4f6210680fe127fe9e8f13666f8147223aff` |
| `block-size-1m.lz4` | 14216 | `fbe250805cf6739f04ad2c3c6b520bd39689dd3da2cf320a1ea6e1e8b74009cc` |
| `block-size-4m.lz4` | 14216 | `9665d3bec6a131548566b0de43b2e1bbb33d9512cf50e9339a199fa87199c50e` |
| `uncompressed-block.lz4` | 22191 | `07a940f553de597586eb488687685c65df1f0ba5785fab8ada30b2b48c37f86a` |
| `concatenated.lz4` | 5462 | `dbfd0634d769f0160607809c3d486d0b8b7ad17c4cfaab3c14fbba7667ec1bab` |
| `legacy.lz4` | 2412 | `3a699fd5783b30cdb980f021a8eba49f45d6ee90469625edc21f86fa344109b8` |
| `nested-lz4.zip` | 35036 | `13795c44847e48fbbafbfec847ddbc0d6a7feaf3a4b42ecf2f546665f7365925` |

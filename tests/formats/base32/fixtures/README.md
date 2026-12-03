# Base32 Fixtures

`LZ4_STREAM.base32` and `LZ4_STREAM.base32hex` were produced with Python
3.12's standard-library `base64.b32encode` and `base64.b32hexencode` from the
project-owned `docs/formats/LZ4_STREAM.md`. Python is used only to create the
fixtures; no source code is included.

`nested-base32.zip` was produced with .NET `System.IO.Compression.ZipArchive`
and stores both encoded files unchanged.

The decoded input is 1,155 bytes with SHA-256
`a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294`.

| Fixture | Bytes | SHA-256 |
|---|---:|---|
| `LZ4_STREAM.base32` | 1,848 | `28826b7cd1af2e6901ff65144299894bb4e969173ff65e97ad74745d396be2f7` |
| `LZ4_STREAM.base32hex` | 1,848 | `ed89bb7737d7ca9b845357e0c84d87d392bade8c18a2ca189006a7cc52b849da` |
| `nested-base32.zip` | 2,172 | `4e8fb34a8c4e0a58182bbe339394a3a5d28cac8c50c00df6a02153348b5b1ef5` |

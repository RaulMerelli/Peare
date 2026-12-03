# Base16 Fixtures

`LZ4_STREAM.base16` was generated with Python 3.12's standard-library
`binascii.hexlify` from the project-owned `docs/formats/LZ4_STREAM.md`.
Python is used only to create the fixture; no source code is included.

`nested-base16.zip` was produced with .NET `System.IO.Compression.ZipArchive`
and stores `LZ4_STREAM.base16` unchanged.

The decoded input is 1,155 bytes with SHA-256
`a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294`.

| Fixture | Bytes | SHA-256 |
|---|---:|---|
| `LZ4_STREAM.base16` | 2,310 | `f18f5862377a281e69fbc40357ba93ccd0a5934ed0e34240fc417cde5d422148` |
| `nested-base16.zip` | 837 | `908cc57d08919847a6992505a52a4c7b7514ff495d9861c6736866d8d28f5747` |

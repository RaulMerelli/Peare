# Base64 Fixtures

`LZ4_STREAM.base64` was generated with Python 3.12's standard-library
`base64.b64encode` from the project-owned `docs/formats/LZ4_STREAM.md`.
Python is used only to create the fixture; no source code is included.

`nested-base64.zip` was produced with .NET `System.IO.Compression.ZipArchive`
and stores `LZ4_STREAM.base64` unchanged.

The decoded input is 1,155 bytes with SHA-256
`a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294`.

| Fixture | Bytes | SHA-256 |
|---|---:|---|
| `LZ4_STREAM.base64` | 1,540 | `73ecf70a1273058de72cf49f730f7f6058e81111f1fda00f3b02b2d30208d6ef` |
| `nested-base64.zip` | 1,047 | `bc11302eba8f14add04d24a8fae76634ec10ef480e04101712392fcadf077607` |

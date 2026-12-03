# Quoted-Printable Fixtures

`LZ4_STREAM.qp` was generated with Python 3.12's standard-library
`quopri.encodestring` from the project-owned
`docs/formats/LZ4_STREAM.md`. LF line separators emitted by the encoder were
converted to CRLF as required by RFC 2045. No encoder source is included.

`nested-quoted-printable.zip` was created with Python 3.12's standard-library
`zipfile` module and stores `LZ4_STREAM.qp` unchanged.

| Fixture | Bytes | SHA-256 |
|---|---:|---|
| `LZ4_STREAM.qp` | 1,469 | `b8c34b2baac81baa643a862003e1dc25cc9a1c7d868b0a3b91028c705abed7e9` |
| `nested-quoted-printable.zip` | 1,593 | `59f1b9d13bd3926a8e5389dc6a7acb770bd11071498f82decbe5038b7600ce4c` |

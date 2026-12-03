# Adobe ASCII85 Fixture

`LZ4_STREAM.a85` was generated using Python 3.12's standard-library
`base64.a85encode` from the project-owned document `docs/formats/LZ4_STREAM.md`.
It uses Adobe framing, line wrapping at 75 characters, and no tuple padding.
Python's implementation is used only to generate this fixture; no code is
included in Peare.

```text
py -3.12 -c "import base64; from pathlib import Path; p=Path('docs/formats/LZ4_STREAM.md').read_bytes(); Path('tests/formats/ascii85/fixtures/LZ4_STREAM.a85').write_bytes(base64.a85encode(p, adobe=True, wrapcol=75, pad=False))"
```

The decoded input is 1,155 bytes with SHA-256
`a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294`.
The encoded fixture is 1,467 bytes with SHA-256
`8e1ebd9e25ba76008e8999e3cc4b130ba55362581d0c4929a49a201cbd2c9371`.

`nested-ascii85.zip` was created with .NET `System.IO.Compression.ZipArchive`.
It stores the same stream without the optional `<~` opening marker, so nested
format discovery must use the `.a85` name. The encoded entry bytes are otherwise
unchanged.

| Fixture | Bytes | SHA-256 |
|---|---:|---|
| `nested-ascii85.zip` | 1,221 | `45abd41ca4c77744e6b7a08e3b4598b81c579cb19c36ae3b6272a9271572e588` |

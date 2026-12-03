# Adobe ASCIIHex Fixture

`LZ4_STREAM.ahx` was generated using Python 3.12's standard-library
`binascii.hexlify` from the project-owned document `docs/formats/LZ4_STREAM.md`.
The encoded digits are wrapped at 80 columns and terminated by `>`; Python is
used only to generate the fixture, and no library source is included in Peare.

```text
py -3.12 -c "import binascii; from pathlib import Path; p=Path('docs/formats/LZ4_STREAM.md').read_bytes(); h=binascii.hexlify(p).decode('ascii'); Path('tests/formats/asciihex/fixtures/LZ4_STREAM.ahx').write_text(chr(10).join(h[i:i+80] for i in range(0,len(h),80))+chr(10)+'>', encoding='ascii', newline='')"
```

The decoded input is 1,155 bytes with SHA-256
`a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294`.
The encoded fixture is 2,340 bytes with SHA-256
`5ef5dec9cfe5528330c70390b67ee118ba55a5b3408f537c3b23d0a2ab220c62`.

`nested-asciihex.zip` was created with .NET `System.IO.Compression.ZipArchive`
and stores `LZ4_STREAM.ahx` unchanged.

| Fixture | Bytes | SHA-256 |
|---|---:|---|
| `nested-asciihex.zip` | 880 | `aa0a8e324b32903b2c71fc01662cbee4476463df10458c4d18be7815b44dbb2f` |

# EGG Reader

PeareOpener reads ALZip EGG archives. Format detection uses the `EGGA` signature
and does not depend on the filename suffix.

## Coverage

The reader parses file records, directory metadata, UTF-8 and Korean legacy
filenames, parent-directory references, and per-file blocks. It exposes member
payloads through lazy byte stores and verifies each decoded block with its
CRC-32 value.

| Feature | Coverage |
|---|---|
| Compression | Store, raw Deflate, BZip2, AZO, and LZMA |
| Encryption | ZipCrypto, AES-128/256, and LEA-128/256 |
| Archive layout | Single-volume, split volumes, and solid archives |
| Names and metadata | UTF-8, CP932, CP949, parent paths, Windows and POSIX metadata |

Split archives are joined by their volume IDs. Continuation files must be in the
same directory as the first volume. A missing, duplicate, or inconsistent
continuation is rejected.

## Verification

`tests/test_egg_abi.py` exercises the public Opener C ABI against CC0 fixtures
from the pinned `alkegi/unegg` test corpus. It compares every member's path,
length, and CRC-32 with the upstream independent-reader expectations. The
fixture provenance and source revision are recorded in
[`tests/formats/egg/fixtures/README.md`](../../tests/formats/egg/fixtures/README.md).

The test set covers the compression and encryption methods listed above,
including a solid archive and two multi-volume sets. Unsupported compression
method IDs and unsafe member paths fail rather than being exposed as valid data.

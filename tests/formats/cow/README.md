# Legacy COW fixtures

All payloads come from the project-owned [MINIX fixture](../minix/README.md).
No QEMU or UML source is included in Peare. The original source image is
`../minix/fixtures/v1-14.img`; copy it as `base.img` for the backed cases.

| File | Independent creation method |
| --- | --- |
| `fixtures/standard.cow` | QEMU 2.0.94 `qemu-img convert -f raw -O cow v1-14.img standard.cow` |
| `cases/empty.cow` | QEMU 2.0.94 `qemu-img create -f cow -b base.img empty.cow` |
| `cases/overlay.cow` | Copy `empty.cow`, then QEMU `qemu-io -c "write -P 0x5a 512 512" overlay.cow` |
| `cases/uml-v3.cow` | UML utilities 20070815.4 `uml_mkcow uml-v3.cow base.img` |
| `cases/uml-v3-padded.cow` | UML utilities 20040406 `uml_mkcow uml-v3-padded.cow base.img`, built with 64-bit `time_t` |
| `cases/chain.cow` | QEMU `qemu-img create -f cow -b overlay.cow chain.cow` |
| `cases/no-base.cow` | QEMU `qemu-img create -f cow no-base.cow 4M` |
| `cases/nested.zip` | 7-Zip 19.00, ZIP containing `standard.cow` |

QEMU 32-bit and 64-bit Windows builds from 2014-07-29 produced identical
`standard.cow` bytes. The old QEMU binaries came from the historical
[32-bit](https://qemu.weilnetz.de/w32/2014/) and [64-bit](https://qemu.weilnetz.de/w64/2014/) build archives.
The UML tool was built from the [Debian source archive](https://archive.debian.org/debian/pool/main/u/uml-utilities/)
with a Windows I/O portability adapter. The adapter supplies a relative working
directory, zero-initialized allocation and POSIX file operations; the COW
header and bitmap generation remain the upstream tool's. Its `uml_moo -b`
output matched the base image for both UML layouts. The chain conversion
matched the overlay output. No upstream source is distributed here.

QEMU `qemu-img convert -f cow -O raw overlay.cow overlay.raw` produced SHA-256
`96e632f7ff36f2801aa0d30bc17aa123938c3c5fa9fdedc95e2155a658b4a2fb`.
The standalone conversion and UML merge matched the base SHA-256
`91610a11d10d13a264fb6a96dfad10c594237671bb48f51ab51e0212bdad53ed`.

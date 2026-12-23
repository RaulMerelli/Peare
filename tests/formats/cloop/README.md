# Cloop fixtures

The source disks are project-owned [MINIX fixtures](../minix/README.md).
The independent [cloop](https://archive.debian.org/debian/pool/main/c/cloop/)
0.63.1 and 2.01.5 `create_compressed_fs` programs produced the images using
`create_compressed_fs <source> 49152`. They were compiled for Windows with
small POSIX, byte-order and binary-I/O compatibility headers. No cloop source
or executable is included. The 0.63 source copy used for generation zeroed the
unused preamble bytes to avoid exposing uninitialized process memory.

| Image | Source | SHA-256 |
|---|---|---|
| `legacy32.cloop` | `v1-30.img` | `31814151d5020125f82ad93a76212931aea8cc5d5fec14a5026ebf092ddd0f82` |
| `modern64.cloop` | `v2-14.img` | `790eed44c2d17079d58ac04aa48d12d4b6c86b71f7afde79a54dbfa6623bc5a4` |

The matching independent `extract_compressed_fs` programs returned 147456 bytes
per image. The first 131072 bytes matched the source SHA-256; the remainder
was zero padding. Windows bsdtar created `cases/nested.zip` from `modern64.cloop`.
Its SHA-256 is `90966d8048d3fc815929bb60e3dc1f1f0f3879aa1eae6f61ab6f51fc9689e005`.

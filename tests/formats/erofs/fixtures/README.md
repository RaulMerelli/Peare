# EROFS fixtures

Images were made with independent `mkfs.erofs` builds. The first four and the
external device pair used the Windows build from Izba 0.1.0-rc1, which reports
erofs-utils 1.9 and supports DEFLATE. The remaining images used a Windows build
of [erofs-utils 1.9.1](https://git.kernel.org/pub/scm/linux/kernel/git/xiang/erofs-utils.git/)
at `d3fbccba6e409c100843563b416c47cd82c87ca0`, with platform compatibility
fixes outside the project. No tool sources are included. Timestamps were fixed
with `-T0`.

The small input tar contained the working-tree bytes of `README.md` as
`readme.txt`, `docs/development/ADDING_OPENER.md` as `nested/guide.md`, and
`tests/formats/tar/fixtures/docs.tar` as `nested/archive.tar`. Images used
`--tar=f --sort=none`. Expected input hashes are in `tests/test_erofs_abi.py`.

| Image | Additional options |
| --- | --- |
| `plain` | None |
| `chunked` | `--chunksize=4096` |
| `deflate`, `lz4`, `lzma`, `zstd` | `-zdeflate`, `-zlz4hc`, `-zlzma`, `-zzstd` respectively, `-C65536` |
| `fragments`, `lz4-fragments` | DEFLATE or LZ4HC, `-C65536 -Efragments,ztailpacking` |
| `lz4-48bit` | `-zlz4hc -C65536 -E48bit` |
| `legacy` | `-zlz4hc -C65536 -Elegacy-compress` |
| `dedupe` | `-zlz4hc -C65536 -Ededupe,fragments,ztailpacking` |
| `metabox` | `-zlz4hc -C65536 -m65536:lz4hc` |
| `smallblocks` | `-b512 -zlz4hc -C4096 -E48bit,fragments,ztailpacking` |

The three `large-*` images used a separate tar containing `README.md`,
`docs/SUPPORTED_FORMATS.md`, `src/opener/fs/Jffs2Reader.cpp`,
`docs/development/ADDING_OPENER.md` and `docs/architecture/ARCHITECTURE.md`
at their original paths. `large-compact` used `-zlz4hc -C4096`, `large-full`
used `-zlz4hc -C65536 -Elegacy-compress`, and `large-fragments` used
`-zdeflate -C65536 -Efragments,ztailpacking,dedupe`.

The sibling `devices` directory contains the primary image and blob from
`--chunksize=4096 --blobdev=external.blob` using the small input. The sibling
`containers/nested.tar` and `nested.zip` contain `plain.erofs`, packed with
Windows bsdtar.

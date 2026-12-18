# JFFS2 fixtures

The inputs were the Windows working-tree bytes of `README.md` as `readme.txt`,
`docs/development/ADDING_OPENER.md` as `nested/guide.md`, and
`tests/formats/tar/fixtures/docs.tar` as `nested/archive.tar`.
Expected SHA-256 hashes are in `tests/test_jffs2_abi.py`.

The images were generated with `mkfs.jffs2` from
[mtd-utils 2.3.0](https://github.com/sigma-star/mtd-utils/releases/tag/v2.3.0).
All use 4096-byte pages, 65536-byte erase blocks, fake timestamps and padding.

| Image | Additional options |
| --- | --- |
| `little.bin` | `-l`, default compression |
| `big-rtime.bin` | `-b -n -x zlib`, RTIME |
| `plain.bin` | `-l -m none` |
| `lzo.bin` | `-l -x zlib -x rtime -X lzo` |
| `devices.bin` | `-l` with a device table containing `/dev`, `/dev/null` and `/dev/zero` |
| `incremental.bin` | Base image with `guide.md` and `readme.txt`, then an `-i` append replacing `readme.txt` with the guide and adding `archive.tar`; the two outputs were concatenated |

`nested.tar` is in the sibling `containers` directory. It was made with
Windows bsdtar from `little.bin`.

# JFFS fixtures

The input tree contained the Windows working-tree bytes of `README.md` as
`readme.txt`, `docs/development/ADDING_OPENER.md` as `nested/guide.md`, and
`tests/formats/tar/fixtures/docs.tar` as `nested/archive.tar`.

The images were created with [mtd-utils v1.0.0](https://github.com/sigma-star/mtd-utils/tree/v1.0.0)
using `mkfs.jffs -d input -a little -o little.bin` and
`mkfs.jffs -d input -a big -o big.bin`. The historical tool was built with
MinGW using local compatibility headers for POSIX types and calls; these
fixtures contain regular files and directories only.

Expected payload hashes are checked by `tests/test_jffs_abi.py`.
`containers/nested.tar` was created with Windows bsdtar from `little.bin`.

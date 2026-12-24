# Amiga SFS fixtures

`sfs0.hdf` and `sfs2.hdf` are 4 MiB standalone volumes formatted by the
independent `amidisk` 0.1.0 tool, source revision
`7cdaa66918b8480c76d87577152332cdba2ce6eb`
([project](https://github.com/alfishe/amidisk), GPL-3.0-only). The tool's
`create --size 4M --format SFS-Test --dostype sfs` and `sfs2` commands created
the respective SFS0 and SFS2 images. Its `mkdir` and `put` commands added
`Nested`, `empty.bin`, `HELLO.TXT`, `Nested/second.txt`, and `Nested/Large.bin`.

The payloads came from the existing project-owned fixture files
`dc42/payloads/HELLO.TXT`, `apple_single/fixtures/sample-data.txt`,
`jffs2/fixtures/plain.bin`, and `narc/fixtures/payloads/empty.bin`.
`amidisk check --deep` reported both images valid with 4 files and 2
directories; `amidisk ls` exposed both nested files.

`sfs2-rdb.hdf` is an 8 MiB RDB disk made by the same tool with
`create --size 8M --layout "DH0:*:sfs2:SFS-Test"`; `mkdir` and `put` added a
nested directory and two project-owned payloads. Its deep check passed with
2 files and 2 directories. SHA-256:

- `sfs2-rdb.hdf`: `74082001a23abed158735f9c42f7ef298764664636c23e2d38fb5bf879c80107`
- `sfs0.hdf`: `0cc2d746eb8aee4a106cc5a0becbfcc1393abc392de3a1968d0098411a64c62d`
- `sfs2.hdf`: `1d6a920f311698c423049b46ba2e97137fa68feb1727f5ea2ad76d760b750b37`

The generator is not linked into Peare and no `amidisk` implementation code is
included. These are small synthetic tool-produced fixtures, not vendor or
historical disk images.

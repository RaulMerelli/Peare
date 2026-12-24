# Amiga PFS3 fixture

`basic-pfs3.hdf` is a 16 MiB standalone PFS3 filesystem image formatted with
the independent `libpfs3` 0.1.6 tool from
https://github.com/metaneutrons/pfs3 (LGPL-3.0-or-later). Its `format` and
`Writer` APIs created the filesystem, root file, and nested directory/file.
The source payloads are `dc42/payloads/HELLO.TXT`,
`apple_single/fixtures/sample-data.txt`, and `jffs2/fixtures/plain.bin`.
The independent library reopened and compared all three files before the
fixture was copied into this tree. SHA-256:
`1fea41d84d2ade2ef2805eb4b842b9a4293cc3d1c72b0c6a667b189688c3fbda`.

No `libpfs3` implementation code is included in Peare. The fixture is a small
synthetic filesystem produced by an independent implementation; it is not a
historical or vendor-produced disk image.

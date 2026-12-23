# Bochs fixtures

Bochs 3.1 `bximage` converted the project-owned [MINIX](../minix/README.md)
`v1-14.img` to growing and sparse images with `-func=convert -imgmode=growing`
or `-imgmode=sparse`. QEMU 10 `qemu-img compare -f bochs -F raw` also
verified the growing image against the source. Bochs `bximage` converted the
sparse child back to flat and committed the undoable journal on disposable copies.

The external fixture utility linked the unmodified Bochs 3.1 disk implementation.
It used `sparse_image_t::create_image` and `redolog_t::create` / `write` to
write sectors 0, 3, 70, 400 and 1024 from `v2-30.img` into a sparse child or
an undoable/volatile journal. The base is `v1-14.img`. The two independent
Bochs conversions matched the expected sector overlay. No Bochs source or
binary is included in Peare. The volatile journal is paired with an explicitly
named base for testing; normally Bochs deletes its temporary volatile journal.
7-Zip 19.00 created `cases/nested.zip` from both standalone images.

| File | SHA-256 |
|---|---|
| `growing.img` | `7d78d8a1f315d22e8df34a923a2d4c0a470cdd92488298cc44afa8b76a4cae7e` |
| `sparse.img` | `c4a5cbfc2465e29526581a9dafda13a4cb1f35ed3d9521d9c2b85cf855960582` |
| `layer1` | `5b3988b93221810222756fe28c2de4383b4a6a7ab70fbc92fb55b6bf38aa3bd2` |
| `undoable.redolog` | `11c9865a6d8665aa40e6e9956576fdac9d3db6190d786336dfeee8fe07354972` |
| `volatile.redolog` | `f13ce18e0b50fd721299c72f8461d9ab501b40248cadbcad048bb0cacfb15e3d` |
| `nested.zip` | `3fc6553389fd3ede636510ae32badb0872017d0c10f89b2b1f85005b77e7d716` |

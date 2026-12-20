# ROMFS Fixtures

`fixtures/basic.img` was created by the independent `genromfs` 0.5.2 utility
(MSYS2 package `genromfs-1~0.5.2-1-any.pkg.tar.zst`) from the project-owned
payload tree in `input/`:

```text
genromfs -V PEARE -d input -f fixtures/basic.img
```

The volume label is `PEARE`. The image contains a root directory, a nested
directory, an empty file, and regular files. The archive wrappers contain this
image as their sole member: `nested.tar` was created with bsdtar/libarchive
3.8.9, and `nested.zip` with 7-Zip 19.00. No third-party source or tool binary
is part of Peare.

The sample is a regular ROMFS image produced by the external formatter, not by
Peare or by test code. Payload SHA-256 values are asserted through the public
Opener ABI, both directly and when nested in TAR/ZIP. The image is small and
contains no third-party or restricted data.

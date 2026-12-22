# QNX 4 fixtures

The hard-disk and floppy images were created with Peter Waechtler's independent
[dinit 0.1 formatter](https://alarsen.net/files/dinit.tgz) (GPL-2.0-or-later).
The formatter was built on Windows with a small host compatibility layer for
POSIX file I/O and device-size checks. No formatter source is part of Peare.
The images were formatted with `dinit -h hard.img 128` and
`dinit floppy.img 2880` on preallocated files. No boot image was supplied.
The files contain the formatter's filesystem metadata, not program binaries.
SHA-256:

- `hard.img`: `51d41a0b8133dca417c407a2010421a007ce3697636cf4f947b43ec991c5d6c5`
- `floppy.img`: `d3c640d161020eb6f7b0c60e98107cabfe338c42b7a3572ee5c388e52ad4a268`

`../containers/hard.zip` wraps `hard.img` with 7-Zip 19.00 using
`7z a -tzip -mx=9 hard.zip hard.img` for nested detection.

The optional `PEARE_QNX4_SAMPLE` test reads an external QNX 4 image. One
example is `qnx_4.24_mf2hd.img.lz` from
[Aaru's corpus](https://github.com/aaru-dps/Filesystems/tree/devel/QNX%204%20filesystem).
The compressed file has SHA-256
`6a156fa188f069381763111921a2e359a094e945c6b999bdfc8a0769cdf09004`.
That image is not the populated test below. For `PEARE_QNX4_SAMPLE`, use the
decoded `qnx4.bin.gz` from [Dissect's QNX corpus](https://github.com/fox-it/dissect.qnxfs/blob/6ede4719016d6b88ad69cb9f9bd0f8393960c1ac/tests/_data/qnx4.bin.gz).
The compressed SHA-256 is `eae2cd6f37d105fe4b8e79b181d31236a05e46a777cf07e37165c0eb2d0222fd`;
the decoded SHA-256 is `213c260d08c9a98db3237a7b6a64a89d504780f282e3e754a64fb52075dab408`.
The expected paths and payloads come from the upstream tests. The boot sector's
redistribution rights are unknown, so neither copy is included here.

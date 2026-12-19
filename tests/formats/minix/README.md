# MINIX Fixtures

The first six images were generated with the independent
[fuse-mfs](https://github.com/redcap97/fuse-mfs) mkfs at commit
`c7d1644b8c6d5eba81fe75ede0b3aee8a99c7230`. The NetBSD-derived tool
was compiled for Windows with a portability shim; no tool code is part of
Peare. Images contain only project-owned files and a symbolic link.

| Image | Tool build | Block size | Prototype |
|---|---|---:|---|
| v1-14.img | V1 | 1024 | large |
| v1-30.img | V1 long names | 1024 | small |
| v2-14.img | V2 | 1024 | small |
| v2-30.img | V2 long names | 1024 | large |
| v3-1024.img | V3 | 1024 | large |
| v3-4096.img | V3 | 4096 | small |

The small prototype contains `README.md` as `readme.txt`,
`docs/development/ADDING_OPENER.md` as `nested/guide.md`, and the link
`link` to `nested/guide.md`. The large prototype also includes
`tests/test_writer.py` as `nested/large.py`. The tool was run with
`-B <block-size> -T 0 <image> <prototype>`; prototypes requested 128 blocks
and 64 inodes for small images, or 1536 blocks and 128 inodes for large ones.
The nested TAR and ZIP were created with Windows bsdtar from `v1-14.img`.

`v3-shift.img` uses the same mkfs with `-B 1024 -z 1 -T 0` and contains
`docs/development/ADDING_OPENER.md` and `src/opener/fs/ErofsReader.cpp` as `readme.txt` and
`indirect.cpp`. `util-v1.img` is an empty 1024-block V1 image made with
`mkfs.minix` from util-linux 2.42.4, using `-1 -n 14`.

The input hashes refer to the bytes at generation time, not the checkout's
line endings. The source files are project-owned; no external sample payloads
are included.

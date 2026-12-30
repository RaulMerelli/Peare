# JFS1 Version 2 Fixture

`jfs1-version-2.img.zst` is a Zstandard-compressed image created by the
independent `mkfs.jfs` formatter from
JFSutils 1.1.15, using an external journal. The formatter source is available
from <https://jfs.sourceforge.net/project/pub/jfsutils-1.1.15.tar.gz> and is
licensed under GPL-2.0-or-later. No formatter source is included in Peare.

The image was formatted from a 128 MiB regular file with:

```text
jfs_mkfs.exe -J device=<path-to-external-journal> <path-to-image>
```

`external-journal.img` was first initialized with
`jfs_mkfs.exe -J journal_dev <path-to-external-journal>`. Both files were
created as empty disposable files for this operation. The formatter reported
successful completion. Its source assigns `JFS_VERSION` (2) when an external
journal is used; inline-journal formatting assigns version 1.

The primary superblock at offset `0x8000` contains magic `JFS1`, little-endian
version 2, and a 4096-byte block size. `file` 5.46 reports 261728 blocks. Peare
detects the image as JFS. This is JFS1 with superblock version 2; it is not AIX
JFS2/J2FS. Keep the external journal beside the image for a complete sample
pair.

SHA-256:

| File | SHA-256 |
| --- | --- |
| `jfs1-version-2.img.zst` | `82722f4fa1b5d9b1e8bb2bdc558d129cb5a45afbe27027c8860e09d0c9332318` |
| `external-journal.img` | `edbc51b0e1ee2b49727784fdd15720e2a718198a1bcaed52c34c2f19efee0311` |

# System V BFS fixtures

`empty.img` is the uncompressed image embedded in
[syzkaller's generated BFS test](https://github.com/google/syzkaller/blob/6d8cd38e2e11f13f9c5d662d48fb1bf82a7644cb/sys/linux/test/syz_mount_image_bfs_0).
The upstream project is Apache-2.0. Its image generator ran `mkfs.bfs` with
`-V syzkal -F syzkal -N 48` on a 32 KiB image. The image contains only `.` and
`..`. The base64 and zlib transport was decoded without changing the image.
SHA-256: `ffbc98c313620a8f5113ec67e48d89ce70294187f3e77a196dade81e14a02f29`.

`../containers/empty.zip` wraps that image with 7-Zip 19.00 using
`7z a -tzip -mx=9 empty.zip empty.img` to exercise nested detection.

For optional populated-image verification, set `PEARE_SYSV_BFS_SAMPLE` to the
decoded `dellunix_mf2hd.img.lz` from
[Aaru's sample corpus](https://github.com/aaru-dps/Filesystems/tree/devel/Boot%20File%20System).
The image is not redistributed: its redistribution rights are unknown. Its
SHA-256 is `e0ad1a2a780e80de2f755b20c435b41c4c6befa6724fb8d5dc3e13d3ea782c7`.
FsRover 0.6.1 independently listed 11 files and extracted `fssetter` with
SHA-256 `506fb047672b75795d7fea9e2a454101069465b7488d91d2f1d62f9393310ed6`.

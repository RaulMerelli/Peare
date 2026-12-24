# BeFS fixtures

These are small generated filesystem test images from the public Aaru
`Filesystems` test corpus at revision
`e425abd2740124c9bcbac57badeb560b3d8f2739`:

- `beos_r3.1.img` comes from `Be File System/beos_r3.1.img.lz`.
- `beos_r4.5.img` comes from `Be File System/beos_r4.5.img.lz`.
- `beos_r5.img` comes from `Be File System/beos_r5.img.lz`.

The LZIP transport was decompressed without changing the image bytes. The
corpus describes these as filesystem-plugin test images. The R3 and R5 logs
identify Aaru Filesystem Tester (Setter) 4.5.99.2020 and the BeOS version used;
the R4.5 filename is the only version evidence available for that image. The
fixtures contain generated directory, filename, permission, and attribute test
data, not a retail BeOS installation or application binaries.

SHA-256:

| File | SHA-256 |
| --- | --- |
| `beos_r3.1.img` | `0e3bbc763f109dc351e99cca1812e08a176b6785a4a4bddc09aa944d2f67e3aa` |
| `beos_r4.5.img` | `9aa314b2269c0d89b8bf6bdd1b2aa650bae3bb52e0a2d87c0cf2b2cc62e658cf` |
| `beos_r5.img` | `df7fe00a427677a80d0557c980f71973a48d4e50bfc8e9f362c48326dbbd0d8a` |

The upstream corpus does not provide a separate license file for these generated
test images. They are retained here as minimal independent test fixtures; no
third-party executable or operating-system payload is included.

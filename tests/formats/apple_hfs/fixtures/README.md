# Classic HFS fixtures

CiderPress II 1.2.0 created the HFS volumes with `cp2 cdi`. The inputs are
project-owned fixtures; no HFS bytes were authored by Peare or by a script.

| Volume | Method and source |
| --- | --- |
| `classic.po` | 800 KiB HFS; created `Documents:Nested`, added `dc42/payloads/HELLO.TXT` and renamed it to a Mac Roman name. Imported `apple_single/fixtures/apple-single-v2.as` into the nested directory for both forks. |
| `classic.image` | The same HFS content in a CiderPress II Disk Copy 4.2 wrapper. |
| `catalog.po` | 400 KiB HFS; added 220 copies of `dc42/payloads/HELLO.TXT` as `P000.TXT` through `P219.TXT` to span catalog nodes. |
| `overflow.po` | 800 KiB HFS; added 34 copies of `erofs/containers/nested.zip`, removed alternate files, then added `jffs2/fixtures/plain.bin` to force overflow extents. |

`containers/nested.zip` contains `classic.po` and was made with CiderPress II.
The independent `cp2 test` command checked the volumes. The ABI tests compare
file and fork bytes against the original inputs, including positioned reads
across fragmented extents. Paths above are relative to `tests/formats`.

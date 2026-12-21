# Macintosh MFS fixtures

The independent [mfsjs](https://github.com/minorbug/mfsjs) writer at commit
`2933d524d55123edf26935dde98a6bebe3622079` created these 400 KiB volumes
using its public MFSVolume API. No MFS bytes were authored by Peare. The
payloads are project-owned files under `tests/formats`.

| Volume | Creation |
| --- | --- |
| `classic.dsk` | Added `dc42/payloads/HELLO.TXT` as Hello, both `apple_single/fixtures/sample-*.txt` forks as Dual Fork, and Empty. |
| `multi.dsk` | Added `jffs2/fixtures/plain.bin` as Large and the two sample forks as Dual Fork. |
| `fragmented.dsk` | Added four long-named copies of `erofs/containers/nested.zip`, deleted two, then added `jffs2/fixtures/plain.bin` as Large. |
| `names.dsk` | Added Hello payloads under Mac Roman, slash, percent, dot and dot-dot names. |
| `forks.dsk` | Added a resource-only file and a data-only file. |

`containers/nested.zip` was created with 7-Zip 19.00 from `classic.dsk`.
CiderPress II 1.2.0 `cp2 test` verified all volumes; its extraction of Large
from `multi.dsk` matched the source SHA-256. ABI tests compare all payload
and fork hashes, including positioned reads across fragmented blocks.

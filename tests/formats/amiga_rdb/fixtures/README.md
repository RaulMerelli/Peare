# Amiga RDB fixtures

[amitools](https://github.com/cnvogelg/amitools) 0.10.2 created these images with
`rdbtool` and `xdftool`. The payloads are project-owned files from this repository.
No fixture bytes were authored by Peare.

| Image | Independent creation |
| --- | --- |
| `dual.hdf` | `rdbtool create chs=64,4,32`, `init rdb_cyls=2`, two named FFS/OFS partitions and an unformatted third partition. `xdftool` added HELLO.TXT, Nested/Large.bin and sample-data.txt. |
| `large-block.hdf` | Same geometry, one FFS partition with `bs=4096`; `xdftool` added HELLO.TXT. |
| `variants.hdf` | Same geometry with DOS7 and DOS6 partitions; `xdftool` added a hard link, soft link, directory and project payloads. |
| `large-volume.img` | `rdbtool export dh0` from `large-block.hdf`. |

HELLO.TXT comes from `dc42/payloads/HELLO.TXT`, Large.bin from
`jffs2/fixtures/plain.bin`, and sample-data.txt from
`apple_single/fixtures/sample-data.txt`. `xdftool list` independently checked
the volume layouts. `containers/nested.zip` was created with 7-Zip 19.00 from
`dual.hdf`. ABI tests compare file bytes against the original inputs.

# Amiga RDB and OFS/FFS

Peare reads the Amiga Rigid Disk Block partition table in raw hardfiles and
opens OFS/FFS partitions as separate, lazily enumerated volumes. It also opens
standalone OFS/FFS volumes. Detection uses the disk structures, not the suffix.
RDB checksums, partition bounds and linked lists are checked. Bad-block mappings
are applied to partition reads when present.

The OFS/FFS reader handles DOS0 through DOS7, including international names,
directory-cache variants, long names, file extension blocks, and hard links.
Soft links expose their stored target as bytes; they are not followed. Filesystem
block sizes from 512 to 32768 bytes are detected from the volume. PFS3 volumes
with the `PFS\1` or `PFS\2` on-disk signature are also read through the Amiga
volume module. The current PFS reader supports the standard reserved-block
layout, directory chains, nested directories, and regular file extents. PFS
long-filename extensions, extended file sizes, deleted-directory browsing,
link entries, and non-ASCII case folding are not implemented.

The module also reads standalone and RDB-partitioned Amiga SmartFilesystem
volumes with standard SFS0 (`SFS\0`, structure version 3) and SFS2 (`SFS\2`,
structure version 4) layouts. SFS metadata checksums and both root copies are
validated; directories are read from their object-container chains and file
data from the shared extent tree. Soft and hard links are not exposed, and the
reader does not replay unfinished SFS transactions. SFS2's 48-bit file-size
field is parsed, but no multi-gigabyte fixture is included. Writing is not
supported.

The [RDB fixture record](../../tests/formats/amiga_rdb/fixtures/README.md),
[PFS3 fixture record](../../tests/formats/amiga_pfs3/fixtures/README.md), and
[SFS fixture record](../../tests/formats/amiga_sfs/fixtures/README.md) list
their independent tools and verified cases. Bad-block remapping is implemented
but does not yet have an independent positive fixture.

## References

- [Amiga RDB and filesystem tools](https://github.com/cnvogelg/amitools)
- [Amiga filesystem format overview](https://wiki.amigaos.net/wiki/AmigaDOS_Manual:_AmigaDOS_Packets)
- [PFS3 on-disk structure notes](https://www.zxpress.ru/en/zxnet/real.speccy/dokumentaciya-k-pfs3)
- [PFS3AIO reference implementation](https://github.com/tonioni/pfs3aio) (format reference only; no source is included in Peare)
- [Independent Rust PFS3 reader/writer documentation](https://docs.rs/libpfs3/0.1.6/libpfs3/)
- [AmigaOS file-system types and SFS variants](https://wiki.amigaos.net/wiki/UserDoc:AmigaOS_File_Systems)
- [SFS0/SFS2 on-disk format notes](https://github.com/alfishe/amidisk/blob/main/doc/sfs2-format.md) (independent format reference; no code is included in Peare)

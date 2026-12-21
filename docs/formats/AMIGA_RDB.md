# Amiga RDB and OFS/FFS

Peare reads the Amiga Rigid Disk Block partition table in raw hardfiles and
opens OFS/FFS partitions as separate, lazily enumerated volumes. It also opens
standalone OFS/FFS volumes. Detection uses the disk structures, not the suffix.
RDB checksums, partition bounds and linked lists are checked. Bad-block mappings
are applied to partition reads when present.

The filesystem reader handles DOS0 through DOS7, including international names,
directory-cache variants, long names, file extension blocks, and hard links.
Soft links expose their stored target as bytes; they are not followed. Filesystem
block sizes from 512 to 32768 bytes are detected from the volume. Other Amiga
filesystems, including PFS and SFS, are not interpreted. Writing is not supported.

The [fixture record](../../tests/formats/amiga_rdb/fixtures/README.md) lists the
independent tool and the verified cases. Bad-block remapping is implemented but
does not yet have an independent positive fixture.

## References

- [Amiga RDB and filesystem tools](https://github.com/cnvogelg/amitools)
- [Amiga filesystem format overview](https://wiki.amigaos.net/wiki/AmigaDOS_Manual:_AmigaDOS_Packets)

# Apple II CP/M

Peare reads Apple II CP/M 140 KiB SoftCard disks and 800 KiB CP/AM disks.
The 140 KiB layout supports DOS and ProDOS sector order. CP/M has no volume
signature or stored geometry; detection checks the directory at the known
locations and requires at least one valid file. Blank disks are not detected.
If both sector orders validate, the `.do`, `.dsk`, or `.po` suffix selects the
order; without one the reader reports ambiguity.

The reader joins 16 KiB extents, handles 8-bit and 16-bit allocation pointers,
and reads file data on demand. Missing allocation blocks use the CP/M fill
byte `E5`. File lengths use the last record count and byte count; a zero byte
count means 128 bytes. User 0 files are at the root; other users appear in
named navigation groups to avoid collisions. The reserved 5.25-inch boot-area
entry is not exposed as a file. Other CP/M geometries, CP/M 3 metadata and
writing are not supported.

Independent CiderPress II fixtures cover both 140 KiB orders and the 800 KiB
layout, including multi-extent data. See the
[fixture record](../../tests/formats/apple_cpm/fixtures/README.md).

## References

- [Apple II CP/M format notes](https://ciderpress2.com/formatdoc/CPM-notes.html)
- [CP/M 2.2 disk formats](https://seasip.info/Cpm/format22.html)

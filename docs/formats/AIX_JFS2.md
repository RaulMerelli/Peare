# AIX JFS2

Peare has a read-only reader for the evidenced AIX JFS2 superblock version 2
layout. It accepts a direct JFS2 logical volume or an AIX original/big volume
group supplied as multiple physical volumes. The current LVM path supports
linear, unmirrored, unstriped logical volumes. It does not replay the JFS2
journal.

The parser reads the primary or secondary `J2FS` superblock, the aggregate
inode table extent, the fileset inode map, inode extents, directory trees, and
file data. Reads are lazy. Invalid offsets, extents, volume geometry, or LVM
metadata are rejected rather than presented as empty files.

## Evidence and scope

IBM documents the 4 KiB superblock location, the `J2FS` signature locations,
512-byte on-disk inodes, and the role of VGDA/VGSA and physical-to-logical
partition maps. Those references establish the high-level layout and LVM
concepts, but do not publish every field offset used by this reader.

The committed fixture is synthetic test data generated outside Peare by the
`sample_vg()` test generator in `andrewkrug/aromnt` v0.12.0, pinned in the
fixture README. It exercises two AIX-style PVs, a JFS2 LV with scattered
partitions, files, a sparse preallocated file, and directory trees. This is
not a disk created by AIX and is not an independent AIX implementation oracle.
Consequently, support is not claimed as validated against an AIX-produced
volume.

The parser currently rejects striped or mirrored JFS2 LVs and does not claim
support for scalable VGs, journal replay, snapshots, or other untested JFS2
versions and features.

## References

- [IBM: JFS2 file system layout](https://www.ibm.com/docs/en/aix/7.2.0?topic=volumes-jfs2-file-system-layout)
- [IBM: Working with JFS2 i-nodes](https://www.ibm.com/docs/en/aix/7.3.0?topic=volumes-working-jfs2-i-nodes)
- [IBM: Where are superblocks?](https://www.ibm.com/support/pages/where-are-superblocks)
- [IBM: Vary-on process](https://www.ibm.com/docs/en/aix/7.1.0?topic=concepts-vary-process)

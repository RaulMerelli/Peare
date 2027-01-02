# Parallels HDD

Peare detects expandable Parallels disk images from their 16-byte content
signature, not from `.hdd` or `.hds` suffixes. The reader accepts version 2
headers using `WithoutFreeSpace` (BAT offsets in sectors) and
`WithouFreSpacExt` (BAT offsets in clusters). It exposes the logical disk,
then its partitions when a supported partition table is present. Unallocated
guest clusters and images marked empty read as zeroes.

Header, BAT size, data offset, image-size arithmetic, active-state values,
extension location, and allocated cluster bounds are checked before reading.
The format-extension cluster is not decoded, and no extension feature is
exposed as a resource. Parent chains, split-bundle descriptors, and any
non-v2 header are outside the current support claim.

The tracked fixture record identifies an independent QEMU conversion with
non-empty BAT entries and project-owned MINIX content. ABI tests compare the
entire logical disk against its raw input and issue positioned reads across
cluster boundaries. A separate QEMU `parallels-with-bitmap.bz2` image from
commit `c203c3b813be4a012b45cc6e33a2c18512071b1c` was generated on Virtuozzo;
its decompressed form is 3,145,728 bytes with SHA-256
`a4f46c6a5d2054339b147e522bc27cefa5cefd52172bbf87da4a505767af694a`. It uses
`WithouFreSpacExt`, a 1 MiB cluster size, an empty guest BAT, and a
format-extension cluster. Its exact Virtuozzo version and redistribution
terms are unknown, so it stays outside Git and the local ABI test is
conditional. The committed sample covers non-empty guest data for the extended
magic; the legacy magic still lacks sample validation.

The field layout and offset units follow the
[QEMU Parallels expandable image specification](https://www.qemu.org/docs/master/interop/parallels.html).

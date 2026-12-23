# T98-Next NHD

Peare reads single-file NHD images with 256, 512, 1024, 2048 or 4096-byte
sectors. Detection uses the `T98HDDIMAGE.R0` signature, not the extension.
The little-endian header supplies the payload offset and CHS geometry. The
logical disk view is bounded to that geometry; truncated payloads are rejected.

PC-98 partition tables with recognized IPL signatures are exposed as partitions.
Other images use the existing MBR/GPT and filesystem readers, or expose the
whole disk when no partition table is recognized. Nested filesystem support
depends on the filesystem reader. Writing NHD is not supported.

The header layout follows the [86Box image implementation](https://github.com/86Box/86Box/blob/39586b174dfeb675269881f1738f425c1bd309ce/src/disk/hdd_image.c)
and [98imgtools](https://github.com/tsdko/98imgtools). See
[NHD fixtures](../../tests/formats/nhd/README.md) for test provenance and limits.

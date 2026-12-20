# Acorn DFS

Peare reads standard Acorn DFS sector images by validating the two-sector
catalog and the sector ranges of each file. Detection is based on the image
contents, not its extension. Files are exposed beneath virtual `Drive 0` and,
for double-sided images, `Drive 2`; each drive contains the DFS directory
characters such as `$` and `A`.

The reader supports 40- and 80-track SSD/DSD images, both interleaved and
sequential DSD side layouts, and sector-count-trimmed single-sided images. File
data is returned byte-for-byte, and reads are positioned and lazy. The standard
Acorn catalog limit of 31 files per side is supported.

This is not a reader for Watford DFS, HDFS, or Acorn CP/M. See the separate
[Watford DFS reader](WATFORD_DFS.md). It does not interpret
flux-level or nibble images. Standard DFS has no signature, so detection relies
on strict catalog and image-size checks; unusual or damaged catalogs may be
rejected. DFS load/execute addresses and lock state are parsed from the catalog
format but are not exposed as separate public resource metadata by the current
Opener ABI.

Fixtures created by the independent `oaknut-dfs` 16.1.1 tool cover the
documented image layouts, both disk sides, the 31-entry limit, long files, and
content hashes. See the fixture README for provenance.

## References

- [Acorn DFS image layout and catalog](https://old-file-viewer.bobpritchett.com/docs/acorn-dfs-format)
- [Disc Image Manager format notes](https://www.geraldholdsworth.co.uk/documents/DiscImage.pdf)
- [Acorn DFS manual and catalog background](https://acorn.huininga.nl/pub/docs/manuals/Cambridge%20Microcomputer%20Centre/The%20Advanced%20Disk%20User%20Guide.pdf)

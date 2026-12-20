# Watford DFS

Peare detects Watford DFS from the marker and catalog structure in the disk
image, regardless of filename extension. A disk has two catalog sections in
sectors 0–3, with an independent file count in each section and room for up to
62 files. File payloads are exposed byte-for-byte beneath virtual `Drive 0`
and, for double-sided images, `Drive 2`.

Supported layouts include 40- and 80-track single-sided and double-sided images,
with interleaved or sequential DSD sides. The reader decodes the Watford
catalogue's extended file length and start-sector bits and validates sector
ranges before exposing content. It does not interpret flux-level or nibble
images.

Fixtures created by the independent `oaknut-dfs` 16.1.1 tool cover these image
layouts, both sides, and the 62-file catalogue capacity. Their provenance is
recorded in the fixture README. The extended high-bit entries are implemented
from the published layout, but the committed independent-tool fixtures do not
exercise values above the tool's supported 256 KiB range.

## References

- [Disc Image Manager format notes](https://www.geraldholdsworth.co.uk/documents/DiscImage.pdf)
- [Watford DFS catalog format](https://old-file-viewer.bobpritchett.com/docs/acorn-dfs-format/)
- [Acorn DFS manual and catalog background](https://acorn.huininga.nl/pub/docs/manuals/Cambridge%20Microcomputer%20Centre/The%20Advanced%20Disk%20User%20Guide.pdf)

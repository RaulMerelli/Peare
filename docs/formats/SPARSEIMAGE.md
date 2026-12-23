# Apple Sparseimage Reader

Peare opens single-file, unencrypted Apple sparse images (`sprs`, version 3)
by content, regardless of the filename. The Opener exposes the logical disk
as partitions or as a whole disk. Existing partition and filesystem readers
can then open it without expanding the image into memory.

The 4096-byte header stores the band size in 512-byte sectors, the virtual
sector count, and a table of physical slots. Each nonzero table entry names
a one-based virtual band; missing bands read as zero. A full table can point
to another header, with its own table. Reads may cross bands and headers.
Invalid geometry, duplicate or out-of-range bands, overlapping extension
headers, and truncated allocated data are rejected. The 64-bit sector count
is used when present; the 32-bit field is the fallback.

Encrypted images and other header versions are not supported. Sparsebundle
directories and Apple ASIF images are separate formats. No writer is provided.

Public ABI tests compare logical disk bytes and nested files against the
original independent source images. A separate compressed fixture exercises
the first extension header. GUI tests run offscreen. See the
[fixture notes](../../tests/formats/sparseimage/README.md).

References: [libmodi format notes](https://github.com/libyal/libmodi/blob/main/documentation/Mac%20OS%20disk%20image%20types.asciidoc#sparse-disk-image-sparseimage-format)
and [fstool](https://github.com/KarpelesLab/fstool), used as an independent
fixture converter. No fstool source is included in Peare.

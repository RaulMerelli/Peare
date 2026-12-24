# Amiga DiskMasher (DMS)

Peare detects DMS by its `DMS!` signature, not by the filename. A complete
double-density or high-density archive is exposed as one nested `.adf` disk
image. The normal floppy reader then lists a readable AmigaDOS file system.
Non-AmigaDOS disks remain raw images. Sparse or incomplete archives expose only
the decoded tracks; missing tracks are not synthesized.

The reader supports the seven track methods: NOCOMP, SIMPLE/RLE, QUICK, MEDIUM,
DEEP, HEAVY1, and HEAVY2. It validates the archive header CRC, each track-header
CRC, packed-track CRC, and unpacked 16-bit checksum. Track history is preserved
when the solid-state flag carries it forward and reset otherwise. HEAVY Huffman
tables can be reused by later tracks.

Attached banner and FILE_ID.DIZ tracks are exposed separately from disk data.
Encrypted DMS tracks use the password supplied through the public Opener ABI;
FILE_ID.DIZ remains unencrypted. FMS disk type 7 is rejected because it is a
file archive, not a disk image. Damaged or unknown tracks are reported as
errors; the reader does not claim that a partially decoded disk is complete.

Verified coverage includes all seven methods and carried state, DD and HD
images, HEAVY RLE with and without its extra stage, a non-AmigaDOS disk, a sparse
partial image, attached texts, and password-protected HEAVY2. ABI tests compare
the reconstructed bytes with xDMS 1.3.2 output. The independently sourced
fixture provenance and hashes are in the [DMS fixture README](../../tests/formats/amiga_dms/fixtures/README.md).

References: [DMS format notes](https://old-file-viewer.bobpritchett.com/docs/amiga-dms-format),
[xDMS public-domain reference implementation](https://github.com/glaubitz/xdms-debian).
The reference implementation is not part of Peare.

# Bochs disk images

The Opener reads Bochs sparse v1/v2 and redolog v1/v2 images, including growing,
undoable and volatile journals. It presents the logical disk or its partitions.
Flat Bochs images are ordinary raw disks and have no Bochs signature; the raw
disk reader handles them. Detection of structured images uses their headers.

Bochs sparse parents use the preceding final filename character (for example,
`disk1` uses `disk0` if present). The reader checks matching geometry and limits
chain depth. For a journal named `disk.img.redolog`, the base is `disk.img` in
the same directory. Keep both files together. A journal with a custom name does
not identify its base in its header and cannot be resolved automatically.
Growing images need no base. Missing or invalid required bases are reported as
errors; input files are never modified.

Base images may be raw, Bochs sparse/growing, or supported standalone VHD,
VHDX, VDI, VMDK or QCOW images. Differencing formats requiring their own parent
must be supplied in a form the corresponding reader can resolve; unsupported
variants are rejected. VMDK descriptor extents are resolved relative to the
descriptor. See [fixture provenance](../../tests/formats/bochs/README.md) for
the independently generated samples and the public ABI test coverage.

# ProDOS

Peare reads ProDOS filesystem volumes in raw ProDOS block order and DOS 3.3
sector order. Detection checks the volume-directory header and validates its
declared block count against the image size; it does not depend on a filename
extension.

Directories are enumerated one level at a time. Seedling, sapling and tree
files are read lazily, including sparse zero-filled blocks. GS/OS extended
files are exposed as a directory containing Data Fork and Resource Fork, so
neither fork is discarded. Filesystem path lookup is case-insensitive and
GS/OS filename case flags are applied for display.

The reader checks directory-chain bounds and cycles, validates record names,
and refuses invalid fork or index references instead of treating them as
successful data. Pascal areas (storage type 4) and other non-standard storage
types are listed as metadata rather than being presented as ordinary files.
The reader does not parse the UCSD Pascal pseudo-volumes stored in a Pascal
area, 2IMG wrappers, or unrelated disk-image containers. Those are distinct
formats and are not implied by raw ProDOS filesystem support.

ProDOS is read-only. Independent CiderPress II fixtures cover ProDOS and DOS
sector order, seedling/sapling/tree allocation, deep directories, GS/OS forks,
renamed-file detection, and positioned reads. See the fixture record for
source and generation details. Other filesystem types and Pascal-area content
need separate samples and coverage before support is claimed.

## References

- [ProDOS file organization](https://prodos8.com/docs/techref/file-organization/)
- [ProDOS 8 Technical Note 25: Non-Standard Storage Types](https://prodos8.com/docs/technote/25/)
- [GS/OS Technical Note 8: Filenames with lowercase characters](https://prodos8.com/docs/technote/gsos/08/)
- [CiderPress ProDOS format notes](https://ciderpress2.com/formatdoc/ProDOS-notes.html)

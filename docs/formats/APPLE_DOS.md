# Apple DOS

Peare reads Apple DOS volumes by validating the VTOC geometry and following the
catalog and track/sector-list chains. Detection uses the image contents rather
than its extension. Supported geometries use 256-byte sectors with 13, 16, or
32 sectors per track and a VTOC version/track count consistent with the image.
Sixteen-sector images may be in DOS sector order or ProDOS block order. The
reader accepts the standard 35-track layout and larger valid geometries,
including tested 50-track/32-sector and 80-track/16-sector images.

Catalogs are read through their linked sectors. File sector lists are checked
for cycles, invalid coordinates, duplicate indices, and inconsistent allocated
sector counts. Sparse data sectors read as zeroes. Text files use DOS's
sequential convention and end at the first zero byte; integer BASIC, Applesoft
BASIC, and binary files use their length headers. Other file types expose their
allocated data sectors without guessing an internal record format.

The reader is read-only. It does not interpret nibble/WOZ track encodings, 2IMG
wrappers, or DOS program semantics. The DOS format does not encode enough
information to distinguish sequential text from random-access text reliably;
the sequential interpretation is used. Sparse trailing sectors without a
nonzero track/sector entry cannot be assigned a file length from the DOS
metadata.

Independent CiderPress II 1.2.0 fixtures cover 13-sector DOS 3.2, 16-sector
DOS 3.3 in DOS and ProDOS block order, 50-track/32-sector and 80-track/16-sector
images, linked track/sector lists, text and binary headers, detection without
an extension, and all image variants nested in a compressed ZIP. See the
fixture README for provenance and generation details.

## References

- [CiderPress II Apple DOS format notes](https://ciderpress2.com/formatdoc/DOS-notes.html)
- [CiderPress II filesystem notes](https://ciderpress2.com/gui-manual/fsnotes.html)
- [CiderPress II command-line image creation](https://ciderpress2.com/cli-tutorial/create.html)

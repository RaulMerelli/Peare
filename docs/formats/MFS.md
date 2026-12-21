# Macintosh MFS

Peare reads standalone Macintosh File System (MFS) volumes. MFS has one flat
directory; Finder folder metadata does not create filesystem directories.
Data and resource forks are read through the 12-bit allocation map. A file
with a resource fork is shown as a folder containing Data Fork and Resource
Fork. File payloads are read on demand, including fragmented allocation chains.

Names use Mac Roman. Slash and percent are escaped as `%2F` and `%25`;
the special names `.` and `..` are escaped as well. A nonzero file version
is appended as `%vHH` to distinguish otherwise identical names. Writing is
not supported. Open disk image wrappers separately through their container.

The [fixture record](../../tests/formats/apple_mfs/fixtures/README.md) describes
independently generated images and the CiderPress II checks.

## References

- [Apple Inside Macintosh: Files](https://developer.apple.com/library/archive/documentation/mac/Files/Files-99.html)
- [MFS format notes](https://ciderpress2.com/formatdoc/MFS-notes.html)

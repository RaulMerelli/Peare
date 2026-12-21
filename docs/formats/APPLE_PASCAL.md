# Apple Pascal

Peare reads standalone Apple Pascal (UCSD p-System) filesystem volumes in
ProDOS block order and in 140/160 KiB DOS 3.3 sector order. Detection uses the
volume directory, not the extension. The directory spans four blocks and can
hold 77 entries. Files are contiguous and are read lazily from their original
blocks; the final block byte count determines the file length.

The reader validates the volume size, directory count, file names, extent
bounds and overlap. Files retain their stored bytes, including Apple Pascal
`.TEXT` page encoding. The filesystem has no subdirectories. ProDOS Pascal
areas and other UCSD p-System filesystem layouts are not included. Writing is
not supported.

Independent CiderPress II fixtures cover block and DOS sector order, files
spanning blocks, a directory crossing a block boundary, and nested opening.
See the [fixture record](../../tests/formats/apple_pascal/fixtures/README.md).

## References

- [Apple Pascal filesystem notes](https://ciderpress2.com/formatdoc/Pascal-notes.html)
- [Apple II Pascal 1.3 manual](https://archive.org/details/apple-ii-pascal-1.3)

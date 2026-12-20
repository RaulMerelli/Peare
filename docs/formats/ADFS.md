# Acorn ADFS

Peare recognizes ADFS from its allocation map and directory structures rather
than a filename suffix. It lists each directory on demand and returns file
contents as positioned views over the original image.

The reader handles S/M/L old-map images, D images with an old map and new
directories, zoned-map E/F/G images, E+/F+/G+ Big-directory variants, and
zoned ADFS hard-disc images with FileCore's sector offset.
It resolves multi-zone file fragments, validates map and directory checks,
supports nested directories and reads files spanning multiple extents. At
640 KiB, the interleaved and sequential side layouts have identical capacity
and no discriminator in the old map; Peare uses immediate child-directory
structure when available and otherwise selects sequential layout. That
ambiguous case cannot be decided from size alone.

Names preserve printable ASCII. Non-ASCII bytes and path-unsafe bytes are
rendered as `%HH` escapes so directory separators remain unambiguous. The
reader does not write ADFS images and does not claim repair or recovery
behavior.

Independent generated fixtures and their provenance are documented in
[`tests/formats/adfs/fixtures/README.md`](../../tests/formats/adfs/fixtures/README.md).

## References

- [RISC OS PRM: FileCore](https://riscos.com/support/developers/prm/filecore.html)
- [RISC OS PRM: FileCore New Map](https://riscos.com/support/developers/prm/filecorenew.html)
- [Gerald Holdsworth, Guide to Disc Formats](https://www.geraldholdsworth.co.uk/documents/DiscImage.pdf)

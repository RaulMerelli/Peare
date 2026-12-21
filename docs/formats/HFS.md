# Macintosh HFS

Peare reads standalone classic Macintosh HFS volumes. HFS+ and HFSX use a
separate reader. HFS wrappers containing an embedded HFS+ volume are not
handled as classic HFS; open the embedded volume separately.

The reader follows the catalog B-tree on demand and reads data and resource
forks from allocation extents, including the extents overflow tree. Names
are decoded as Mac Roman. Files with a resource fork are shown as a folder
with Data Fork and Resource Fork entries. A slash in a Macintosh name is
displayed as a colon to keep paths unambiguous. Writing is not supported.

Independent CiderPress II fixtures cover nested directories, Mac Roman names,
dual forks, multi-node catalogs, fragmented data and a Disk Copy 4.2 wrapper.
See the [fixture record](../../tests/formats/apple_hfs/fixtures/README.md).

## References

- [Apple Inside Macintosh: Files](https://developer.apple.com/library/archive/documentation/mac/Files/Files-99.html)
- [HFS format notes](https://ciderpress2.com/formatdoc/HFS-notes.html)

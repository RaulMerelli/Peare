# Macintosh HFS

Peare reads standalone classic Macintosh HFS volumes. An HFS wrapper containing
an HFS+ volume is detected as HFS+ and opened at its embedded extent. HFSX
volumes are standalone; the HFS+ reader handles them separately from classic HFS.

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
- [Apple TN1150: HFS wrapper](https://developer.apple.com/library/archive/technotes/tn/tn1150.html)

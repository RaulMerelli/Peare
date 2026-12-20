# Apple DART

The Opener reads DART disk images with fast word-RLE, best LZHUF, and
uncompressed chunks, including raw chunks in compressed images. It exposes
the reconstructed disk data and sector tags separately. Nested filesystems
are opened when supported by the corresponding reader. DART resource-fork
checksums are not available in a standalone data fork and are not verified.

Header validation checks the supported media types, sizes, chunk table and
input bounds. Invalid compressed chunks are rejected. DART is read-only.
The [independent fixtures](../../tests/formats/dart/fixtures/README.md) cover
fast and best compression, raw chunks and nonzero tags, compared against the
original source disk hashes. Other media sizes and standalone uncompressed
images do not yet have independent fixture coverage.

References: [DART format notes](https://ciderpress2.com/formatdoc/DART-notes.html)
and [LZHUF notes](https://ciderpress2.com/formatdoc/LZHuf-notes.html).

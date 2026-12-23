# 86Box Extended HDI

Peare reads single-file HDX images with 512-byte sectors. Detection uses the
eight-byte signature, not the filename. The 40-byte little-endian header contains
the payload size, sector size and CHS geometry. A zero payload size falls back
to the geometry. The reader bounds the disk view to the declared size and uses
the normal partition and filesystem readers for its contents. Header translation
fields do not change the stored byte layout. Writing HDX is not supported.

The layout follows the [86Box HDX format](https://86box.readthedocs.io/en/latest/dev/formats/hdx.html).
Independent fixtures and their provenance are recorded in
[HDX fixtures](../../tests/formats/hdx/README.md).

# AppleSingle

Peare recognizes AppleSingle by its content signature and reads versions 1 and
2. The header and entry descriptors use big-endian values. Each descriptor's
offset and length are checked against the source before a lazy byte range is
exposed.

The Opener lists every entry, including IDs it does not interpret. It preserves
the original bytes. Data Fork and Resource Fork entries are eligible for normal
nested-format detection. Other entries remain raw resources. Version-specific
labels are used for known entry IDs; unknown IDs remain visible as hexadecimal
entry numbers.

AppleDouble is handled separately. See [AppleDouble](APPLE_DOUBLE.md).

AppleSingle has no standard filename extension; `.as` is commonly used. Peare
does not rely on that suffix.

The version 2 layout is described by [RFC 1740](https://www.rfc-editor.org/rfc/rfc1740).
Version 1 is described by Apple's [A/UX Toolbox documentation](https://bitsavers.org/pdf/apple/mac/a_ux/aux_3.0/AUX_3.0_AUX_Toolbox_Macintosh_ROM_Interface_1992.pdf).

The public C ABI tests cover malformed headers and positive version 1 and 2
fixtures from independent writers. They verify that both forks are listed and
that reading each fork returns the original payload bytes. Fixture provenance
is recorded in `tests/formats/apple_single/fixtures/README.md`.

# Apple II 2IMG

The Opener reads 2IMG headers by content, including 52-byte and 64-byte
headers, DOS sector order, ProDOS block order, and 35-track nibble images.
The original disk or nibble bytes remain available as separate resources.
Comments and creator data are exposed unchanged when present. The WOOF
zero-length block-data convention is supported.

Standard 13-sector 5-and-3 and 16-sector 6-and-2 nibble tracks are decoded
with address and data checksum checks. The resulting sector image is a derived
resource, not a byte-for-byte copy of the nibble stream. If tracks cannot be
decoded consistently, only the original nibble data is exposed. Protected or
nonstandard tracks are not reconstructed. Nested filesystems are handled by
the normal Opener dispatch.

The [independent fixtures](../../tests/formats/twoimg/fixtures/README.md)
cover DOS, ProDOS, both standard nibble encodings, comments, creator data,
and nested file extraction. The format is read-only.

Reference: [2IMG format notes](https://ciderpress2.com/formatdoc/TwoIMG-notes.html).

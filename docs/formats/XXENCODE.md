# XXencode Reader

Peare detects XXencoded data by its `begin` block and encoded payload, including
blocks that use the standard XX alphabet and blocks that include a 64-character
translation table. It accepts mail preambles and trailing text, multiple blocks,
and LF, CRLF, or CR line endings. Detection uses the header and first valid data
line; opening validates every line and the complete block. Each block is exposed
as one embedded file.

The alphabet is `+-0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz`.
Each data line starts with its decoded byte count and carries up to 45 bytes.
The zero-count line is optional; when present it must be followed by `end`.
Payload padding bits and every encoded character are validated.

The `.xxe` and `.xx` suffixes are recognized. Content is the primary detector;
the suffix only resolves an otherwise ambiguous block that is also valid UUencode.
No checksum is present in the classic framing. The separate TUGLIB `xX`-prefixed,
checksum-bearing transfer protocol is not currently supported.

The ABI tests use an XXencode sample produced by an independent reference encoder.
Its source, version details, and payload hash are recorded in the fixture README.

References: [XXENCODE(1), University of Utah, 1990](https://www.math.utah.edu/~beebe/support/myman2html/testdata/okay/xxencode.html);
[The TUGLIB Server, MAPS 7, Appendix B](https://www.ntg.nl/maps/07/maps.pdf#page=119).

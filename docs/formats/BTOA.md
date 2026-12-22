# btoa

Peare opens classic `xbtoa Begin` and `xbtoa5` streams as a single file.
Detection uses the header rather than the filename. A text preamble up to
64 KiB is accepted; a binary preamble is not. The reader accepts LF and CRLF,
the `z` zero-word abbreviation, and the version 5 `y` space-word
abbreviation. It checks the declared length, padding, the three footer
checksums and, for version 5, each line checksum. The encoded name is used
only when it is a safe single filename; otherwise the output is `decoded.bin`.

The decoder reads the stream into memory and is limited to Qt's signed
integer buffer size. Corrupt streams are rejected; btoa's separate repair
workflow and writing btoa are not supported. Trailing mail text after the
footer is ignored.

The public ABI tests use the independent [libxad fixtures](../../tests/formats/btoa/fixtures/README.md)
for both dialects, zero words, all byte values and a partial final word.

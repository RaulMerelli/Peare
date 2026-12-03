# Adobe ASCIIHex Reader

Peare reads Adobe ASCIIHex streams through the public Opener ABI. The reader
ignores space, tab, carriage return, line feed, form feed, and null bytes. It
requires the `>` end marker, rejects invalid characters and non-whitespace data
after the marker, and pads a final unmatched high nibble with a zero low nibble.

ASCIIHex has no opening signature. Peare therefore recognizes standalone data
only through the `.ahx` and `.asciihex` suffixes; it does not classify arbitrary
text containing hexadecimal characters as an encoded file.

The fixture was generated with Python's standard-library `binascii.hexlify`
from the project-owned [LZ4 stream reader document](LZ4_STREAM.md). Its exact
command and payload hash are recorded in the fixture README.

Reference: [Adobe PostScript Language Reference, Third Edition, ASCIIHex
filters](https://www.adobe.com/jp/print/postscript/pdfs/PLRM.pdf#page=145).

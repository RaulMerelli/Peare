# BinHex 4.0

Peare detects BinHex 4.0 from its encoded content, not the filename. It decodes
the 6-bit text alphabet and run-length encoding, validates the header, data-fork,
and resource-fork CRCs, and exposes the raw header and both forks without
changing their bytes. The filename is decoded from MacRoman.

Input must have a BinHex start and end delimiter, valid alphabet and line
whitespace, a version-0 header, matching CRCs, and no bytes after the two forks.
The current implementation accepts encoded files up to the signed 32-bit byte
limit because it decodes into memory.

The layout and CRC process follow [RFC 1741](https://www.rfc-editor.org/rfc/rfc1741).
The ABI fixtures were generated independently with macutils `binhex`; they cover
data and resource forks, run-length encoded repeated data, and empty forks.
Provenance and hashes are in `tests/formats/binhex/fixtures/README.md`.

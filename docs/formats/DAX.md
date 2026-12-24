# DAX compressed ISO

Peare reads DAX versions 0 and 1 as a seekable compressed disc. It detects the
`DAX\0` signature, not the extension, and lists ISO 9660/Joliet or UDF files
through the existing filesystem readers. DAX is distinct from CISO and ZISO.
The Writer does not create DAX images.

The 32-byte header gives the uncompressed size and version. Frames cover 8192
bytes each. The tables contain absolute 32-bit offsets and 16-bit lengths;
version 1 also has non-compressed frame ranges. Other frames contain zlib
streams. The last frame may contain padding beyond the logical disc size.
The reader validates table bounds and decodes frames on demand with an 8192-byte
output limit and zlib checksum validation. Invalid or unsupported data is not
silently treated as a plain frame.

The [fixture record](../../tests/formats/dax/fixtures/README.md) describes the
independent tools and payloads used for ABI tests. Format references:
[maxcso DAX definitions](https://github.com/unknownbrackets/maxcso/blob/master/src/dax.h)
and [UMDGenCLI](https://github.com/quickstraw/UMDGenCLI).

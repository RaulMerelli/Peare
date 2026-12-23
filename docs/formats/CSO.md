# CSO and ZSO

The Opener reads CISO version 0/1 with raw Deflate or stored blocks, CISO
version 2 with Deflate, LZ4 or stored blocks, and ZISO version 1 with LZ4 or
stored blocks. The v2 high bit selects LZ4 rather than marking stored data.
Index offsets are shifted by the header alignment value. Block size must be a
power of two from 2 KiB to 256 KiB. Reads decode on demand and cache one block.

The decoded image is opened as ISO 9660/Joliet or supported UDF. Other payloads,
unknown versions and invalid indexes are rejected. The index is bounded to
16 million blocks. This is read-only support, not a CSO writer.

The [fixture record](../../tests/formats/cso/README.md) lists independent
maxcso outputs and the input provenance. See the [CSO](https://github.com/unknownbrackets/maxcso/blob/master/README_CSO.md)
and [ZSO](https://github.com/unknownbrackets/maxcso/blob/master/README_ZSO.md) specifications.

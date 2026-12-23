# Compressed Loop

The Opener exposes cloop as a read-only logical disk. It lists partitions when
present, otherwise it exposes `Whole disk`. Reads decompress only the requested
blocks. The logical size is the block count times the block size, including any
zero padding in the final block. Content detection does not require an extension.

The reader handles historical 32-bit and 64-bit indexes, V2 64-bit indexes,
and V4 flagged offsets. V2 and V4 support header-first and header-last layouts.
A nested header-last image requires a source with cheap random access. V4 block
flags select zlib, stored data, XZ, raw LZ4 or LZO1X. Unknown flags, invalid
indexes and oversized blocks are rejected. The maximum block size is 64 MiB.
Corrupt block data fails when read, not necessarily when opened.

Independent cloop 0.63 and 2.01 tools generated the committed images. Their
extractors verified the logical bytes and padding. ABI tests cover positioned
reads across block boundaries, concurrent reads and nested access. V4 methods
and footer layouts are implemented from the [upstream header and driver](https://github.com/KlausKnopper/cloop),
but no independent V4 fixture is currently committed. See the
[fixture record](../../tests/formats/cloop/README.md).

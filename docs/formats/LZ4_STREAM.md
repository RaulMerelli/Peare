# LZ4 Stream Reader

Peare detects standard LZ4 frames, legacy LZ4 frames, and skippable frames by
their content signatures. It reads concatenated standard and legacy frames and
exposes their decoded bytes as one file. Skippable frame payloads are omitted.
The format follows the [upstream LZ4 frame specification](https://github.com/lz4/lz4/blob/dev/doc/lz4_Frame_format.md).

Standard frames support independent and linked blocks, all defined block sizes,
uncompressed blocks, optional content size, block checksums, and content
checksums. Header, block, and content checksums are verified. Frames that
require an external dictionary are rejected because no dictionary is supplied
through the Opener interface. Raw LZ4 blocks are not standalone streams; they
remain supported only by formats that define their block boundaries and output
sizes, including XNB.

The public ABI tests cover linked and independent blocks, checksummed frames,
concatenated frames, and content-based detection without a `.lz4` extension.
Fixture sources and encoder settings are listed in
[`tests/formats/lz4/fixtures/README.md`](../../tests/formats/lz4/fixtures/README.md).

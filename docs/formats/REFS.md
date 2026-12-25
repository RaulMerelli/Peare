# Microsoft ReFS

## Reader coverage

Peare detects ReFS 3.4 volumes from their boot record and exposes directories
and file payloads through the public Opener API. File data is read on demand
from linear container mappings. The checked-in sample uses 4 KiB clusters,
CRC64 checksums, and uncompressed, uncompacted containers.

The current reader is limited to the sampled ReFS 3.4 layout. It does not
support ReFS 1.x, ReFS 3.0-3.3, or later 3.x layouts, including resident and
changed stream records. Compressed or compacted containers, metadata recovery,
checksum validation, alternate checkpoint/root layouts, and write operations
are not supported. A ReFS signature alone does not imply these features.

## Evidence

The independent fixture source, license, checksums, and oracle details are in
the [fixture README](../../tests/formats/refs/fixtures/README.md). The reader
implementation is Peare code; the independently maintained `forefst` utility
was used only as a local reference and content oracle, not included in Peare.

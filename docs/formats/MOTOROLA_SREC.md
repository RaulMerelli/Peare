# Motorola S-Record Reader

Peare reads Motorola S-Record firmware files through the public Opener ABI.
It accepts the standard S0-S3 and S5-S9 record types. S4 is reserved and is
rejected.

The reader validates record lengths, hexadecimal digits, checksums, address
ranges, optional per-block S5/S6 data-record counts, and termination records.
S1, S2, and S3 data records are merged only when their address ranges are
adjacent. Gaps remain separate, and overlapping ranges are rejected. S0 header
bytes, S5/S6 counts, and S7/S8/S9 entry addresses are retained as metadata
resources.

The format uses a one-byte record count followed by a big-endian address, data,
and the one's-complement checksum. S1/S9 use 16-bit addresses, S2/S8 use
24-bit addresses, and S3/S7 use 32-bit addresses. S5 and S6 store the number of
preceding data records in the address field. See the [SRecord Motorola format
reference](https://srecord.sourceforge.net/reference-1.65.pdf#page=135).

Fixtures are independently generated with GNU Binutils `objcopy`; their
provenance and hashes are in
[`tests/formats/srec/fixtures/README.md`](../../tests/formats/srec/fixtures/README.md).

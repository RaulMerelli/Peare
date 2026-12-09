# BlakHole Reader

Peare detects BlakHole archives from the `BH 05 07` signature. The `.bh`
suffix is not required. Records are stored sequentially; each record contains
one member header, its name and comment, then its packed bytes. There is no
central directory.

The fixed record header is 37 bytes:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 4 | Signature: `42 48 05 07` |
| 4 | 2 | Record-header size, including name and comment |
| 6 | 1 | Fixed header size; expected value is 37 |
| 7 | 1 | Format version |
| 8 | 1 | Minimum version |
| 9 | 1 | Flags; bit 0 marks encrypted data |
| 10 | 1 | Compression method |
| 11 | 4 | DOS date and time |
| 15 | 4 | Packed size |
| 19 | 4 | Unpacked size |
| 23 | 4 | Member CRC-32 |
| 27 | 2 | External attributes |
| 29 | 4 | Header CRC field |
| 33 | 2 | Name length |
| 35 | 2 | Comment length |

The record-header size must equal the fixed header size plus the name and
comment lengths. The next record starts after the header, comment, and packed
data. Directory records are recognized by the directory attribute or a
trailing separator in the stored name. Backslashes are exposed as slashes;
unsafe path components are neutralized.

Supported methods:

| Method | Decoder |
|---:|---|
| 0 | Stored bytes |
| 1 | Fuse/LZH, 13-bit dictionary and 4-bit position codes |
| 2 | Raw Deflate; early Deflate identifier |
| 3 | Fuse/LZH, 15-bit dictionary and 5-bit position codes |
| 8 | Raw Deflate |

Encrypted members use the password supplied through the Opener API. The
reader decrypts and checks the 12-byte encryption header, decodes the member,
then validates its unpacked size and CRC-32. A wrong or missing password does
not expose payload bytes. The ABI tests cover encrypted stored and Deflate
members created by PACL.

## Evidence and Limits

The committed fixtures were created by the independent PowerArchiver Command
Line (PACL) 7.00 writer. Public ABI tests compare every payload with the
project-owned source text files. They cover stored, Deflate, encrypted-stored,
encrypted-Deflate, explicit directories, and password failures. PACL documents
BlakHole creation, stored mode, and password use in its [command-line
manual](https://wiki.powerarchiver.com/en:help:pa_command_line_manual_pacl).

A separate real-world sample from
<https://sembiance.com/fileFormatSamples/archive/blakHole/test.bh> was opened
locally. It contains five method-8 files, including DOCX and ODT containers.
It is not committed because its redistribution terms are unknown.

Methods 1 and 3 use the repository's native LHA decoder with the dictionary
and position-code parameters recorded by the historical ZipTV reader. The
method-2 alias is also implemented. No committed independent fixture currently
exercises methods 1, 2, or 3, so those method paths are not sample-verified.
The header CRC field is not checked; it is zero in the committed PACL fixtures.
Member comments are skipped. Member names use the local 8-bit encoding.

The current implementation materializes a member in memory when first read and
rejects members larger than 1 GiB or archives with more than 1,000,000 records.
Split-volume archives are not supported.

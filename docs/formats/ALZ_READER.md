# ALZ Reader

Peare detects ALZ from its content signature. A filename extension is not
required. The reader lists archive members and exposes their decoded payloads
through the public Opener C ABI.

## Implemented

- Stored members (method 0).
- ALZ BZip2 variants (method 1), including DLZ blocks and BZip2 streams.
- Raw Deflate (method 2).
- ALZ obfuscated Deflate (method 3).
- ZipCrypto-encrypted members with a caller-provided password.
- Split volume sets beginning with `.alz` and continuing as `.a00` through
  `.a99`, then `.b00` through `.j99`.
- CRC-32 and unpacked-size validation.
- UTF-8 names with CP949 fallback and rejection of unsafe absolute or
  parent-traversal paths.
- Optional archive comments and terminal records.

## Evidence and limits

The committed fixture is an authentic NIST CFReDS archive created by ALZip.
Its public ABI golden verifies four member paths and payload SHA-256 values.
The fixture exercises method 2 (raw Deflate) in an unsplit, unencrypted archive.
The ABI test also verifies that signature detection works when the sample has
no extension.

Methods 0, 1, and 3, encrypted members, and split-volume sets are implemented
from the published ALZ format description and independent reader references,
but are not covered by committed authentic ALZip samples. They must not be
treated as independently validated by the NIST fixture. Exact interoperability
for those variants remains unverified pending suitable producer-created
fixtures. The ALZip version that created the NIST fixture is unknown.

Each member is decoded and validated in memory on its first read, then cached
for subsequent reads. Very large members can therefore require substantial
memory. ALZ metadata not represented in Peare's public resource model is not
exposed.

## References

- [NIST CFReDS: Searching Container Files](https://cfreds-archive.nist.gov/SearchingContainerFiles.html)
- [NIST CFReDS content ground truth](https://cfreds-archive.nist.gov/StringSearching/content_info-2.txt)
- [ALZ format description](https://github.com/alkegi/docs/blob/master/alz.md)
- [Bandisoft ALZ/EGG help](https://en.bandisoft.com/bandizip/help/how-to-open-alz-and-egg-files/)
- [XADMaster ALZ parser reference](https://github.com/MacPaw/XADMaster/blob/master/XADMaster/XADALZipParser.m)
- [Readwide ALZ reader notes and tests](https://github.com/k1717/Readwide)

These references informed a native Peare implementation. No third-party
implementation source is compiled into Peare.

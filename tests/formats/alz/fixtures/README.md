# ALZ Fixture

`nist-cfreds.alz` is an authentic ALZip-created archive extracted byte-for-byte
from the `archive-alzip` entry in the NIST CFReDS `Searching Container Files`
disk image:

- Source: <https://cfreds-archive.nist.gov/SearchingContainerFiles.html>
- Source image MD5: `6782bae87146dd8bb4dc06ee7462d572`
- Source payload path: `files.dd`; the complete disk image was not retained.
- Fixture size: 38,991 bytes
- Fixture SHA-256: `0ab3d50c263c4fbe5ad21a34ea26807fe1b4a0c4f4e478066caca6199f6f06ae`
- Creator: ALZip; exact version unknown
- Redistribution basis: NIST states that unmarked NIST web information is
  public information that may be distributed and copied:
  <https://www.nist.gov/copyrights-disclaimers>

NIST's content reference is at
<https://cfreds-archive.nist.gov/StringSearching/content_info-2.txt>. It
identifies expected India-related text in the archive. The committed ABI golden
records the four member paths, sizes, and SHA-256 values extracted by Peare.
The sample exercises ALZ method 2 (raw Deflate); it does not independently
validate the other compression methods, encryption, or split volumes.

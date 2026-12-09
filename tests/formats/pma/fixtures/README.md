# PMarc Fixtures

These archives are PMarc-generated samples from the Lhasa test corpus. Lhasa
is ISC-licensed and keeps its test corpus in the same repository; its test
descriptions identify the original PMarc versions and compression methods.
The archived payloads are GNU license texts that permit redistribution.

| Fixture | Generator and method | Member | Payload bytes | SHA-256 |
|---|---|---|---:|---|
| `pmarc124-pm0.pma` | PMarc 1.24 for CP/M; `-pm0-` | `GPL-2.GZ` | 6,912 | `839399ab34fc0c2319b850cbabd0fbd3b7dd79ee36453f8d3d44dc5a600ab1b1` |
| `pmarc124-pm1.pma` | PMarc 1.24 for CP/M; `-pm1-` | `COPYING.TXT` | 25,284 | `66875d5ccf1f362902a3a14fad934fcb69522cc2a2b4f5a84978fe2569c33e45` |
| `pmarc2-pm2.pma` | PMARC2 for MSX-DOS; `-pm2-` | `GPL-2.` | 18,176 | `891ff81846fa2544373b4eec884593050069973c9be6771ed279959721aee739` |

The `-pm0-` and `-pm1-` archives come from Lhasa's `test/archives/pmarc124`
corpus; `-pm2-` comes from `test/archives/pmarc2`. The corpus notes PMarc 1.24
as the creator of the first pair and PMARC2 under openMSX/MSX2 as the creator
of the third. The payloads are GNU GPL version 2 and GNU Library GPL version 2
texts, including the gzip-distributed GPL copy. The ABI tests compare member
path, size, type, and SHA-256. A renamed `.bin` copy verifies content-based
detection.

Source: [Lhasa archive reader and test corpus](https://github.com/fragglet/lhasa).
The Lhasa implementation is not included in Peare; its test corpus is used only
as sample provenance and compatibility reference.

# Veeam VBK

Peare identifies `.vbk` files by their content and reads the internal file tree
for the tested storage generations 9 and 13. The reader parses the snapshot
metadata banks, directory records, file block maps, sparse zero blocks, stored
blocks, and the tested LZ4 block encoding.

## Coverage

| Feature | Status |
|---|---|
| VBK storage generation 9 | Verified with an authentic sample |
| VBK storage generation 13 | Verified with an authentic sample |
| Internal directory and file listing | Verified with both samples |
| Sparse zero blocks, stored blocks, and LZ4 | Verified where present in the samples |
| Encrypted data | Not supported |
| External deduplication data stores | Not supported |
| Patch or incremental references | Not supported |
| Embedded blobs and other compression encodings | Not supported |
| VIB/VRB chain assembly and VBM metadata | Not supported |

These are observed reader capabilities, not a claim that every VBK version or
backup configuration is supported. Official Veeam documentation describes
VBK as a full backup and VIB/VRB as incremental backup files, but does not
publish the VBK binary layout.

## Test evidence

Local public-ABI tests can use the two authentic sample files referenced by the
Dissect archive test suite. Set `PEARE_VBK_SAMPLE_DIR` to a directory containing
`test9.vbk` and `test13.vbk`, then run `pytest tests/test_veeam_vbk_abi.py`.
The test checks the exposed tree, file lengths, and SHA-256 payload hashes.
These external sample files are not included in Peare: their redistribution
rights are not stated, so they are not treated as license-cleared fixtures.
The tests skip when the environment variable or either sample is absent.

## References

- [Veeam backup file types](https://helpcenter.veeam.com/docs/vbr/userguide/backup_files.html)
- [Veeam discussion of the proprietary VBK layout](https://forums.veeam.com/viewtopic.php?f=2&start=0&t=93873)
- [Dissect VBK API](https://docs.dissect.tools/en/latest/api/dissect/archive/vbk/index.html)
- [Dissect VBK implementation and tests](https://github.com/fox-it/dissect.archive/tree/main/dissect/archive/vbk)

Dissect is used only as a technical reference and independent comparison tool.
Its source code is not part of Peare.

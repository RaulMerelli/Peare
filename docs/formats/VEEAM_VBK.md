# Veeam VBK

Peare identifies `.vbk` files by their content and reads the internal file tree
for the tested storage generations 9 and 13. The reader parses the snapshot
metadata banks, directory records, file block maps, sparse zero blocks, stored
blocks, and the tested LZ4 block encoding. It verifies MD5 storage-block digests
when the header declares `md5`.

## Coverage

| Feature | Status |
|---|---|
| VBK storage generation 7 | Parser path implemented from a structural reference; not sample-verified |
| VBK storage generation `0x10008` | Parser path implemented from a structural reference; not sample-verified |
| VBK storage generation 9 | Verified with an authentic sample |
| VBK storage generation 13 | Verified with an authentic sample |
| Internal directory and file listing | Verified with both samples |
| Sparse zero blocks, stored blocks, and LZ4 | Verified where present in the samples |
| Plain storage blocks | Verified with generation 13 |
| MD5 storage-block digests | Verified and checked during payload reads |
| Encrypted data | Legacy layouts reject the documented encrypted-bank flag; no key handling |
| External, archived, or blob-backed block references | Not supported |
| Patch or incremental references inside the VBK tree | Not supported |
| RLE and ZLH/ZLL storage compression tags | Not supported; no matching authentic fixture |
| Embedded blobs and other compression encodings | Not supported |
| VIB/VRB chain assembly and VBM metadata | Not supported |

Veeam's current user guide names RLE, LZ4, and Zstandard compression choices.
The Veeam Agent for Linux guide assigns job-setting values 0 through 4 to None,
RLE, LZ4, Zstd 3, and Zstd 9. These values are not the storage-block tags. The
structural reference lists the separate on-disk tags `RL` (2), `ZLH` (3),
`ZLL` (4), and `LZ4` (7). The available references do not establish the mapping
between the job settings and storage tags, nor the framing of those payloads.
Peare decodes only the LZ4 tag, exercised by the available samples; it does not
infer a codec from similar names or numeric IDs.

The generation 7 and `0x10008` paths follow the referenced descriptor layouts,
but no authentic samples for those generations are currently available to
validate them. These are not verified compatibility claims. Official Veeam
documentation describes VBK as a full backup and VIB/VRB as incremental backup
files, but does not publish the VBK binary layout.

## Test evidence

Local public-ABI tests can use the two authentic sample files referenced by the
Dissect archive test suite. Set `PEARE_VBK_SAMPLE_DIR` to a directory containing
`test9.vbk` and `test13.vbk`, then run `pytest tests/test_veeam_vbk_abi.py`.
The test checks the exposed tree, file lengths, SHA-256 payload hashes,
extension-independent detection, and rejection of a short invalid header.
These external sample files are not included in Peare: their redistribution
rights are not stated, so they are not treated as license-cleared fixtures.
The tests skip when the environment variable or either sample is absent.

## References

- [Veeam backup file types](https://helpcenter.veeam.com/docs/vbr/userguide/backup_files.html)
- [Veeam data compression choices](https://helpcenter.veeam.com/docs/vbr/userguide/compression_deduplication.html)
- [Veeam Agent for Linux compression settings](https://helpcenter.veeam.com/docs/agentforlinux/userguide/compression_deduplication.html)
- [Veeam Agent for Linux 3.0 compression settings](https://helpcenter.veeam.com/archive/agentforlinux/30/userguide/backup_job_info.html)
- [Veeam discussion of the proprietary VBK layout](https://forums.veeam.com/viewtopic.php?f=2&start=0&t=93873)
- [Dissect VBK API](https://docs.dissect.tools/en/latest/api/dissect/archive/vbk/index.html)
- [Dissect VBK implementation and tests](https://github.com/fox-it/dissect.archive/tree/main/dissect/archive/vbk)

Dissect is used only as a technical reference and independent comparison tool.
Its source code is not part of Peare.

# Veeam Backup Reader

The native Opener reads VBK storage and reconstructs forward VIB chains.
The public multipart API accepts the VBM and its storage files in any order.
The manifest selects the latest complete chain among supplied restore points.
Without a manifest, supply one full followed by forward increments, or reverse
increments from oldest to newest followed by the full. The reader checks the
embedded restore-point and object links before applying increments. Missing or
reordered increments are rejected. An increment alone is not a restore point.

## Coverage

| Feature | Evidence |
|---|---|
| VBK generations 9 and 13 | Authentic standalone samples |
| Generations 7 and 0x10008 | Structural implementation; no authentic verification |
| Forward VBK/VIB/VBM | VBR 13, three restore points, independent Veeam restores |
| Active full and forward chain | VBR 13, latest chain checked |
| Reverse VBK/VRB/VBM | Overlay path implemented; no authentic reverse chain verified |
| Stored, RLE, LZ4, Zstandard and zlib | Decoding paths implemented; coverage depends on physical block tags |
| MD5 and BLAKE3-128 | Checked per block when present; BLAKE3 also tested against official vectors |
| Encrypted banks and blocks | Not supported |
| External, archived and blob-backed references | Not supported |

Do not treat the reverse path as verified compatibility. A reverse chain
requires the latest VBK and the intervening VRBs applied backwards. A real
reverse chain and independent restore results are still required to establish
its metadata links and block semantics. Veeam deprecated creating new reverse
jobs in version 13; existing jobs continue to work.

## Chain Resolution

VBM Point, Storage and OIB records associate files with restore points.
The reader checks parent links, rejects missing files and cycles, and selects
the chain containing the requested restore point. Without an explicit point,
it selects the latest complete chain. It does not infer a chain from timestamps.
For incremental chains, the reader also checks each storage's embedded identifiers
against the manifest, including the selected object's OIB and storage ID.
Renaming or swapping storage files does not establish a valid chain.
Before opening a multipart VBM chain, call
`peare_opener_set_veeam_restore_point` with the VBM point number to select a
historical point. Zero selects the latest point. The required storage files
must be supplied; selection does not search the filesystem.
Increment maps replace explicit blocks; absent blocks come from the parent.
File sizes and directory membership are taken from the selected layer.
Unsupported references fail rather than being silently replaced with zeros.
The VIB point-selection path is covered by the authentic VBR 13 fixture. The
same lineage-based selection is implemented for VRB points, but reverse-chain
storage semantics remain unverified without an authentic VRB chain.
Rollback links are followed from the newest full toward older points. This
direction follows Veeam's `COib.FindOlderOibByLink` behavior; it differs from
forward increment links.
Chains without a VBM are checked using the embedded `OibSummary` links.
The VBR 13 fixture covers complete, missing and reordered forward inputs.

Virtual disk resources can contain raw sectors even when their names end in
`.vhdx`. Nested opening detects the partition table from content. The resource
is not a byte-for-byte reconstruction of the original VHDX container.

## Verification

The external [VBR 13 fixture](https://github.com/skelsec/adiskreader-testfiles/releases/tag/v1)
contains generated test data and its creation scripts. The archive is not
redistributed in this repository. Verify its SHA-256 against the upstream
checksums before use. The local fixture provenance records Veeam restore
results and filesystem hashes separately from original disk-container hashes.

Set `PEARE_VEEAM_VBR13_FIXTURE_DIR` to the extracted `chain_default` directory.
Its sibling `ground_truth` directory must contain the original restore report
and per-state `files.json` files. Set `PEARE_VEEAM_VBR13_SUITE_DIR` to the
directory containing the scenario folders. Run:

```text
python -m pytest -p no:cacheprovider tests/test_veeam_vbk_abi.py tests/test_blake3_vectors.py
```

The ABI tests compare file hashes and nested filesystem contents with Veeam
restore results. They cover forward points, compression settings, block
sizes, deduplication settings, active full, and missing parents. Tests skip
when external fixtures are not configured. System Volume Information is
excluded from the filesystem comparison. Unallocated sectors are not
asserted equal to the original source disk.
The forward-chain tests also reject storage files supplied under each other's
names.

For separate externally supplied chains, set `PEARE_VEEAM_FORWARD_CHAIN_DIR`
or `PEARE_VEEAM_REVERSE_CHAIN_DIR` to a directory with the VBM, storage files
and `expected.json`. The latter records `independent_reader`,
`restore_point`, `point_number` (the selected VBM point), and `members` keyed
by path with `size` and `sha256`. A reverse test must select an older point,
not the latest full backup.
The reverse test remains skipped until an authentic chain is supplied.
Do not commit samples without documented redistribution rights.

## References

- [Veeam reverse incremental behavior](https://helpcenter.veeam.com/docs/vbr/userguide/reversed_incremental_backup.html)
- [Veeam backup file types](https://helpcenter.veeam.com/docs/vbr/userguide/backup_files.html)
- [VBM metadata analysis](https://www.synacktiv.com/publications/using-veeam-metadata-for-efficient-extraction-of-backup-artefacts-13.html)
- [Dissect VBK](https://github.com/fox-it/dissect.archive/tree/main/dissect/archive/vbk)
- [VMkatz Veeam reader](https://github.com/nikaiw/VMkatz/tree/main/src/veeam)

The external implementations are references, not imported source or runtime
dependencies.

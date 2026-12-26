# NTFS fixtures

`dftt-ntfs-keyword.dd` is the 8 MiB raw NTFS image from Digital Forensic Tool
Testing, test image 3. Brian Carrier published it on 2003-10-27. The DFTT page
documents resident and non-resident data, fragmented files, and resident and
non-resident alternate data streams, including streams on directories.

Source: <https://www.dftt.org/test3/index.html>
Download: <https://sourceforge.net/projects/dftt/files/Test%20Images/3_%20NTFS%20Keyword%20%231/3-kwsrch-ntfs.zip/download>
License: GNU GPL version 2; the source archive includes `COPYING-GNU.txt`.
MD5: `389e42124eb23c5053ff6596976d6710`

The image is an independent forensic test sample. Its MFT record 3 contains a
resident `$VOLUME_INFORMATION` attribute with version bytes `3.1` (major 3,
minor 1). The source does not identify it as an NTFS 1.0 or 1.1 volume, and it
is not evidence for version-specific compatibility with those early revisions.

## Local-only early-version evidence

`tests/test_ntfs_early_abi.py` accepts raw NTFS volumes through
`PEARE_NTFS_EARLY_V1_0_SAMPLE`, `PEARE_NTFS_EARLY_V1_1_SAMPLE`, and
`PEARE_NTFS_EARLY_V1_2_SAMPLE`. It reads the version from MFT record 3 and
checks opening and root-directory enumeration through the public Opener C ABI.
The v1.1 and v1.2 cases also check a child directory and complete file read.

The local v1.0 volume was created empty by the Windows NT 3.1 beta formatter.
It reports MFT LCN 16. The ABI test verifies its version and empty-root path;
it does not exercise file reads on NTFS 1.0. Its virtual disk and extracted
raw partition are local-only and are not committed.

The local v1.1 volume was produced by a Windows NT 3.1 Advanced Server install
from user-supplied setup media. It contains operating-system files and is not
committed; redistribution rights are unknown. A second local raw volume reports
version 1.2 in `$VOLUME_INFORMATION`, but its source provenance is unknown and
it is not attributed to a Windows release. It is also not committed. These
local checks do not establish compatibility with every early NTFS feature or
layout.

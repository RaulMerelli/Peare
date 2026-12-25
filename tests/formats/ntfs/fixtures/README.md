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

# Microsoft Tape Format Reader

Peare detects the MTF `TAPE` descriptor from content and reads MTF 1.00a media
with 512-byte or 1024-byte format logical blocks. It validates the TAPE
descriptor, recognized descriptor-block checksums, and stream-header checksums.
For supported file records it lists the volume and directory path and exposes
the `STAN` stream bytes through the Opener C ABI. One local sample was
downloaded from the public “Try a sample” link on
[Filepeek's BKF page](https://filepeek.io/bkf), which identifies it as an
NTBackup backup. Its exact producer version and redistribution terms are
unknown, so it is not included in the repository. The local file was 22,528
bytes with SHA-256
`da45f87d54e39d65f756533774e5ce78b77dcff2bd85556b237e7e45a3ae00f4`.
ABI checks compare four paths, sizes, and payload hashes, plus nested dispatch
and deliberately corrupted checksum cases. This is one-sample evidence, not
broad BKF compatibility coverage.

The reader does not decode compressed or encrypted streams, reconstruct sparse
files, join media-spanning backups, or interpret Media Based Catalog streams.
Checksums stored in `CSUM` data streams are not verified. These cases are not
claimed as supported. A single demo does not establish compatibility with every
NTBackup or other MTF producer.

The descriptor and stream layouts follow the
[MTF 1.00a specification](https://denver.aelfhame.net/~jharvre/MTF_100a.pdf).

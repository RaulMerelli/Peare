# QNX 6 Power-Safe

The Opener reads QNX 6 Power-Safe volumes by content. It checks the superblock
checksums and geometry, selects the newer snapshot, and reads directory entries
on demand. Regular files, directories, symbolic-link targets and special entries
are exposed through the public Opener ABI. Links are not followed. The reader
supports both byte orders and direct and indirect block trees.

## Evidence and limits

The [NFI test image](https://github.com/NetherlandsForensicInstitute/qnxmount/blob/f5326fde2e1eca53bdb89d559d3c077fd371270b/tests/qnx6/test_data/test_image.bin)
was compared with its [independent TAR](https://github.com/NetherlandsForensicInstitute/qnxmount/blob/f5326fde2e1eca53bdb89d559d3c077fd371270b/tests/qnx6/test_data/test_image.tar.gz):
paths, types, sizes, file hashes, link targets and positioned reads. The image
also exercises long names and metadata trees. The formatter's `.boot` entry is
not included by the upstream TAR command. The image contains QNX boot code and
is not redistributed here.

The [Dissect test images](https://github.com/fox-it/dissect.qnxfs/tree/6ede4719016d6b88ad69cb9f9bd0f8393960c1ac/tests/_data)
were used to check populated little-endian and big-endian volumes, including
long names and links. These images are also external to the repository.
MMI layout, sparse files and deeply indirect file data have not been verified
against independent populated images. Encrypted volumes are not decrypted;
damaged volumes are not repaired. This is not a recovery guarantee.

Run `tests/test_qnx6_abi.py` through `tests/run_tests.py` with
`PEARE_QNX6_SAMPLE` and `PEARE_QNX6_TAR` set to the NFI files. Set
`PEARE_QNX6_LE_SAMPLE` and `PEARE_QNX6_BE_SAMPLE` for the Dissect images.
The tests check the expected SHA-256 digests and skip absent external samples.

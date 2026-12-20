# ROMFS

Peare reads standard Linux ROMFS images through the public Opener API. Detection
uses the `-rom1fs-` signature and validates the declared image size and the
big-endian checksum over the initial region. File data remains lazy and is read
directly from the source image.

The reader enumerates one directory at a time, follows directory and hard-link
references with cycle checks, and exposes regular-file and symbolic-link bytes.
It also lists block devices, character devices, sockets, and FIFOs as metadata
entries; these do not have extractable file contents. ROMFS is read-only, so
Writer support does not apply.

The reader validates record alignment, names, bounds, record checksums, and the
superblock checksum. The independent fixture covers regular and empty files,
nested directories, renamed-file detection, lazy reads, and ROMFS nested in
TAR/ZIP. Hard-link traversal is exercised by ROMFS directory dot entries;
arbitrary hard-link aliases, symbolic links, and special inode types do not yet
have dedicated fixture coverage. See the fixture README for provenance.
Architectural or vendor extensions beyond standard ROMFS are not claimed.

## References

- [Linux kernel ROMFS documentation](https://docs.kernel.org/6.0/filesystems/romfs.html)
- [Linux kernel ROMFS on-disk definitions](https://github.com/torvalds/linux/blob/master/include/uapi/linux/romfs_fs.h)

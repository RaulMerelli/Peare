# F2FS

The Opener detects 4 KiB F2FS images by content and reads the active valid
checkpoint, NAT journal and node address table. Directories and file data are
read on demand. Inline data and directories, direct and indirect nodes, holes,
hard links and symlink target bytes are supported. Compressed clusters support
LZO, LZO-RLE, LZ4 and Zstandard.

Encrypted file contents require keys and are not exposed as plaintext. Encrypted
directory names are shown as percent-encoded bytes. Special nodes are listed
without opening them as files. Extended attributes and verity metadata are not
exported. The reader does not verify fs-verity or recover uncheckpointed writes.
Zoned devices and block sizes other than 4 KiB are not supported.
For multi-device images, supply the devices in on-disk order through the
multi-source Opener API. Missing or truncated devices are rejected.

The [independent fixtures](../../tests/formats/f2fs/samples/README.md) exercise
checkpoint selection, inline and block directories, sparse node addressing,
links, encrypted names and LZ4-compressed data through the public Opener ABI.
The LZ4 fixture is checked against hashes obtained by the Linux kernel. These
fixtures do not establish LZO, LZO-RLE, Zstandard or multi-device compatibility.

References: [Linux F2FS documentation](https://docs.kernel.org/filesystems/f2fs.html)
and the [F2FS on-disk definitions](https://github.com/torvalds/linux/blob/v6.12/include/linux/f2fs_fs.h).

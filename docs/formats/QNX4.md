# QNX 4

The Opener reads QNX 4 volumes with 512-byte blocks. It recognizes the root
record and QNX directory signature from content, not the filename. It exposes
regular files, directories, hard links and symbolic-link targets. Symbolic links
are not followed. FIFOs are listed as empty special entries. Directory contents
are read on demand; file data is exposed through positioned byte reads.

The reader follows inode and overflow extent records, resolves long names through
`.longfilenames`, and checks block bounds and directory references. It does not
repair the volume or write it. A QNX 6 Power-Safe volume is a different format.

The public ABI tests cover independently formatted hard-disk and floppy images,
renamed images and a nested ZIP. An optional populated image tests directories,
links, long names and positioned reads. See the [fixture notes](../../tests/formats/qnx4/fixtures/README.md)
for provenance and the `PEARE_QNX4_SAMPLE` setting. The populated image is not
redistributed. Fragmented overflow chains have not been independently verified.

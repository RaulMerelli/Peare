# Synthetic AIX JFS2 LVM Fixture

These two compressed images are synthetic test data generated outside Peare
from the `sample_vg()` test generator in `andrewkrug/aromnt` v0.12.0. The
generator source is Apache-2.0 licensed and is pinned here:

<https://github.com/andrewkrug/aromnt/tree/d0053355c82309b58cbc0328b460a5cf62e63ccc/tests/common>

The generator describes the pair as an AIX-style volume group with two
physical volumes. Its `hd1` JFS2 logical volume is scattered across both PVs;
the group also includes a mirrored JFS1 LV and a raw LV. The JFS2 fixture has
4 KiB filesystem blocks and synthetic directories, files, extents, a sparse
preallocated file, and symlinks.

This is not a disk formatted by AIX and does not prove compatibility with an
AIX-produced volume. The generator documents its purpose as testing one
interpretation of the structures, not validating that interpretation against
AIX. No AIX installation media, proprietary files, or personal data are
included. The images were generated twice; both runs produced identical
uncompressed SHA-256 hashes. Zstandard decompression was checked byte-for-byte
against those generated files.

| File | Uncompressed bytes | Uncompressed SHA-256 | Compressed SHA-256 |
|---|---:|---|---|
| `disk0.img.zst` | 44171264 | `6d42fbba454d858abfa89565417f897a5d93e5622b8365c4f4d46f675f8c0b40` | `4818e852823d3ba1991b95e5aca80f0fdfa46ad49e9f4a57d4a24c9f1d08fc9a` |
| `disk1.img.zst` | 33685504 | `a295fdc6a1532b7a5d351091f09522798a0a10bffdcab7da4cad72ab0eb91d9e` | `0a8969dcc1a3fcde6254d48eef7f84185615a24c9e8ae64356bac3a77705aa1d` |

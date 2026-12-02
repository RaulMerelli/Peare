# Nintendo DS NARC

Peare detects NARC by its content signature. It validates the Nitro header and the three FATB, FNTB, and FIMG sections, then exposes each file's original bytes.

The reader supports the standard little-endian beginning and the alternate beginning used by some games. Filename tables are traversed from their root directory; names use Shift-JIS decoding. Archives without filename entries retain their files under stable numeric names.

The Writer creates empty or populated NARC archives using either header beginning. It supports add-file, empty-file and directory creation (including empty directories), file replacement, file or directory rename, and file or recursive directory deletion. Entry names must round-trip through Shift-JIS. Payload data is staged, and updates publish through an atomic replacement after the complete archive has been serialized.

An edit rebuilds the filename table and can assign new numeric file IDs according to the resulting directory traversal. Nintendo DS software that refers to files only by numeric ID may therefore need its companion metadata updated. Preserve the original archive and validate the edited archive in its consuming software before distribution.

References: [Nitro archive layout](https://ds-pokemon-hacking.github.io/docs/universal/resources/nitro/file_system/file_narc/), [FATB layout](https://ds-pokemon-hacking.github.io/docs/universal/resources/nitro/file_system/section_fatb/), and [ndspy NARC behavior](https://ndspy.readthedocs.io/en/v4.0.0/_modules/ndspy/narc.html).

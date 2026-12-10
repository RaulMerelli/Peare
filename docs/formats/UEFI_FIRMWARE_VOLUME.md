# UEFI Firmware Volume Reader

Peare recognizes PI firmware volumes by their `_FVH` signature and validates
the volume header checksum, block map, declared size, and optional extended
header. FFS2 and FFS3 volumes expose active FFS files and their section payloads
through the Opener. The reader checks FFS header and enabled data checksums,
respects erase polarity, and handles extended-size files.

Sections remain byte-exact. Compression and GUID-defined encapsulation sections
are exposed as stored payloads; this reader does not decode their encapsulated
streams. Unknown firmware-file-system GUIDs expose the validated volume header
and metadata but are not interpreted as FFS.

UEFI firmware volumes embedded at the beginning of ELF loadable segments are
discovered as nested containers. The tracked OVMF fixture verifies standard
FFS2 reading through the public C ABI. The local, non-redistributed Lumia VHDX
can be checked end-to-end through its ELF partition by setting
`PEARE_LUMIA_UEFI_VHDX_SAMPLE` to the VHDX path.

## References

- [UEFI PI Specification 1.9, Firmware Storage Code Definitions](https://github.com/UEFI/PI-Specification-Release/blob/main/source/V3_Code_Definitions.rst)
- [UEFI PI Specification 1.9, Firmware Storage Design Discussion](https://uefi.org/specs/PI/1.9/V3_Design_Discussion.html)
- [Debian OVMF package](https://packages.debian.org/bookworm/all/ovmf)

# UPX Reader

Peare detects UPX from a PE section named `UPX1` and its `UPX!` PackHeader. It
validates header and Adler-32 checksums, decompresses the packed image, restores
the PE section layout, and exposes the reconstructed executable as a nested
`UPX_EXECUTABLE` resource. Peare does not execute the file.

## Supported scope

| Property | Implemented | Verified with fixtures |
| --- | --- | --- |
| PE layouts | PE32 x86 (format 9); PE32+ AMD64 (format 36) | PE32+ AMD64 |
| PackHeader revisions | 10 through 14 | Revision 13, emitted by UPX 5.0.2 |
| Compression methods | NRV2B/D/E IDs 2-10; LZMA ID 14 | IDs 2, 5, 8, 14 |
| PE filter | None; filter `0x49` | Both |
| Restored PE data | Sections, imports, base relocations, exports, resources | Imports/relocations, exports, VERSIONINFO payload |

The fixture set verifies the common PE32+ paths, not every combination of
header revision, method ID, or filter. NRV width variants 3, 4, 6, 7, 9, and 10
are implemented by the decoder but do not have authentic PE fixtures. Other
UPX executable families and PE machine types are not supported. The reconstructed
file is not guaranteed byte-identical to the source: overlays are not restored,
and the IAT and bound-import directories are cleared. Do not treat successful
static opening as proof that an executable will run or is safe.

## Verification

`tests/formats/upx/fixtures/README.md` records fixture sources, build commands,
tool versions, and hashes. The fixtures use original MIT-licensed test code,
MinGW-w64 GCC 15.2.0, and the official UPX 5.0.2 Windows release. Each packed
file passed `upx -t`; the ABI tests compare unpacked PE sections with their
source, compare a restored export table, and compare the VERSIONINFO resource
payload. Tests use the public Opener C ABI and never execute fixture programs.

## References

- [UPX 5.0.2 PackHeader implementation](https://github.com/upx/upx/blob/v5.0.2/src/packhead.cpp)
- [UPX 5.0.2 PE implementation](https://github.com/upx/upx/blob/v5.0.2/src/pefile.cpp)
- [UPX 5.0.2 format and method identifiers](https://github.com/upx/upx/blob/v5.0.2/src/conf.h)
- [UPX 5.0.2 release and host binaries](https://github.com/upx/upx/releases/tag/v5.0.2)

These links are technical references only. Peare contains its own PackHeader,
NRV, PE reconstruction, and resource parsing code. No UPX or UCL implementation
source is included. Method 14 reuses Peare's existing LZMA decoder.

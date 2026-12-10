# UPX fixtures

All source programs in `../source/` are original MIT-licensed Peare test code.
The PE32+ originals are built with MinGW-w64 GCC 15.2.0. The VERSIONINFO
resource is compiled with MinGW `windres`; the export fixture is a DLL with two
named exports. The PE32 x86 executable is built with MSVC 2019 x86. The packed
files are produced by the official UPX 5.0.2 Windows x64 release. The x86
fixture uses `--best --no-filter` (NRV2B, no filter). Every packed fixture passes
`upx -t`. Tests do not execute the files.

`sample-win64-*` and `sample-data-*` are PE32+ AMD64 executables. The latter
contains initialized data and branches. The set covers NRV2B (method 2), NRV2D
(5), NRV2E (8), and LZMA (14), both UPX filter `0x49` and no filter, imports,
and base relocations. The resource and export samples separately exercise
VERSIONINFO payload and export-table recovery. The PackHeader revision in these
UPX 5.0.2 outputs is 13. The full hash list below also pins the original inputs.

| Fixture | SHA-256 |
| --- | --- |
| `sample-win32-original.exe` | `231ca5c49c1724570efe391709120b3e31106f732febdf301603554f5111dbd0` |
| `sample-win32-packed.exe` | `afeab26519ed89eb41b4cf8e3f65ab74e2b847221d754d64024aa87d6a78afaa` |
| `sample-win64-original.exe` | `35e466d1da5842269a13056b5edc5dc85d3900ffdd76ca871530161100df1eda` |
| `sample-win64-nrv2b.exe` | `b5670631bab7ac218d96f3c0c706cd88caba2830d42aafda43c4c01a83d5875` |
| `sample-win64-nrv2d.exe` | `3987436c82690e831a578d79fb6116cd0dceb9c58d09ff15a8900b4c000c78aa` |
| `sample-win64-lzma.exe` | `4873b597009f5da0b3523ed2cbddd0f9fa9313f909c4e597b5dfc3ac5b36bca5` |
| `sample-data-original.exe` | `246abd4eaf4c27cffe24302fe388cbe9414d7d0b3721858bf4923b7fe7c84f07` |
| `sample-data-nrv2b.exe` | `c3b4b95078a7770122b2a96cbf3359436932267f6bbf162cfa2893b2b79c2d85` |
| `sample-data-nrv2d.exe` | `7744fd9ca824c786ef541b8a6a3ead16e798f9768ebdde0af03fb8e309dfb6a7` |
| `sample-data-nrv2e.exe` | `30537b6b44ffa63e3e3eb4848ccacbde8ea1d9215a8a30b561a85304fad5346f` |
| `sample-resource-original.exe` | `7fc8c08c7e6af0406ceb4041c1f84b0eef01b1dade8b10efd49298123df01f3c` |
| `sample-resource-packed.exe` | `20444526d609c9379a7340c72981dfaa06ebe08c414c224d39eb02c61863d83c` |
| `sample-exports-original.dll` | `fe26c584ee0f3a73ff73b4104f150be2ec22f5aa4863d3815903725fe633679d` |
| `sample-exports-packed.dll` | `f57399218e7e61b3edbf4a82ab6074f1f3a771f3938c77e98b382e145d9c29d6` |

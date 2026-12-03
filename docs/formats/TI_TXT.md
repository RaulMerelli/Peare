# Texas Instruments TI-TXT Reader

Peare reads TI-TXT firmware images through the public Opener ABI. The reader
supports 16-bit hexadecimal addresses, multiple sections, sparse address
ranges, space- or tab-separated data bytes, and the required `q` end marker
(also accepted as `Q`). Data lines may contain up to 16 bytes. A file may also
begin with data bytes before its first address; those bytes start at address
zero as described by TI's hex conversion utility documentation.

Address alignment is not restricted. Adjacent sections are joined into one
resource, gaps remain separate, and overlapping ranges or data past `0xFFFF`
are rejected. Peare detects the format from content rather than filename.

Fixtures were generated with SRecord `srec_cat` 1.65.0. Their commands,
provenance, and hashes are in
[`tests/formats/ti_txt/fixtures/README.md`](../../tests/formats/ti_txt/fixtures/README.md).

References: [TI-TXT format in the Texas Instruments compiler guide](https://downloads.ti.com/docs/esd/SPRUI03/ti-txt-hex-format-ti-txt-option-stdz0795656.html),
[TI documentation for data before the first address](https://software-dl.ti.com/codegen/docs/c29clang/rel1_0_0_LTS/compiler_manual/other_object_utilities/util_objcopy.html),
and the [SRecord TI-TXT format reference](https://srecord.sourceforge.net/reference-1.65.pdf#page=158).

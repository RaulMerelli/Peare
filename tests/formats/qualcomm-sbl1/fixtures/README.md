# Qualcomm SBL1 fixtures

`sbl1-unsigned.mbn` is a small unsigned 80-byte SBL-header image generated
with the BSD-3-Clause Coreboot `util/qualcomm/mbn_tools.py` implementation at
revision `9abb96c72a11c7d81e49c82d3f65e3f52286d93c`. Its code section is the
`.text` output compiled from `../source/sbl1_fixture.c` with MinGW-w64 GCC; the
header was serialized by Coreboot's `Sbl_Hdr.writePackedData`. The fixture uses
image ID `0x15`, `image_src=80`, and has no signature or certificate chain. It is
a license-safe structural fixture, not a signed production firmware image.
Its SHA-256 is `1ed06c6886d79bc7060cc63a70eec2d1db8e005bb61cdd6e71670ebe043b4dbc`.

The independently obtained Lumia 950 SBL1 partition is proprietary and remains
outside the repository. It was checked locally through the Opener C ABI; its
SHA-256 is `93c3d0f00f52fa57031f7ecd62ee52f6c1187b9799eba2d1f804b8d1c4b00a38`.

# XBE/XPR0 Fixture

`xbe-with-xpr.xbe` is an unsigned structural XBE built with the independent
NXDK `cxbe` utility at commit `112f0f4a52076a6db1f8f67c6ca7b118cc9341e9`.
Its PE input was linked by Microsoft Visual C++ 19.51.36260.0 with one XPR0
texture object. The XPR0 was produced by the freely reusable converter from
`OfficialTeamUIX/UIX-Skin-Collection` at commit
`3ce66fb09ada10f86d6762a7f323e76d2522e861`, using `resources/peare.png` as
input and the `argb8888` option. GNU Binutils `objcopy` 2.46.0.20260210
embedded that converter output as a PE data section before `cxbe` conversion.

The fixture exercises one XPR0 texture descriptor, 2048-byte header padding,
and the texture data span. The converter leaves `0xAD` padding after its
descriptor rather than writing an `0xffffffff` resource terminator. It is not
a bootable Xbox program. The image input is the Peare project logo; the
converter's repository states that its tooling may be reused freely. No
third-party implementation source is included in Peare.

SHA-256: `fb5cf1b135b4e4c24cd30b545415ca09f3f085017f0b035808b852bd613aaf22`.

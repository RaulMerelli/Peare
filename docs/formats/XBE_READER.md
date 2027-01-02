# Xbox XBE Reader

Peare reads the Original Xbox executable header and exposes its certificate,
section metadata, library records, TLS data, kernel thunk table, and embedded
resources through the public Opener ABI. It does not verify XBE signatures,
emulate an Xbox, or decode GPU texture formats.

## Embedded XPR0

The reader recognizes XPR0 packages embedded in XBE sections. It validates the
package and header bounds, enumerates 20-byte resource descriptors, and exposes
each descriptor's metadata and original bytes. Resource kinds 0, 1, and 4 are
labelled vertex buffer, index buffer, and texture; other kind values are
preserved and labelled unknown rather than discarded.

For each descriptor, Peare exposes the byte span beginning at its data offset
and ending at the next greater data offset, or at the end of the XPR0 package
when no later offset exists. This is a raw package span, not a decoded or
semantically sized GPU object. The descriptor's `Format` and `Size` values are
reported verbatim. Texture swizzling, mip layout, vertex/index interpretation,
and exact logical payload lengths are not inferred.

The normal resource-table terminator is `0xffffffff`. The independent fixture
generator used for the current one-resource test leaves `0xad` header padding
in place of that marker, so the reader also accepts an `0xadadadad` word as
the observed padded-table end. This observed variation is documented as
fixture evidence, not asserted as a universal XPR rule. XPR1 and XPR2 are not
treated as XPR0. In particular, the documented XPR1 layout is a separate
indexed archive with names and file offsets, not the 20-byte XPR0 resource
table; it needs separate format handling.

## Evidence

`tests/fixtures/xbe/xbe-with-xpr.xbe` is a structurally generated, unsigned,
non-bootable XBE containing one XPR0 texture. Its fixture README records the
independent tools and input provenance. The ABI test checks the XBE and XPR0
resource tree, descriptor bytes, and exact data-span hash. Multi-resource XPR0
packages and all type-specific GPU layouts do not yet have independent fixture
coverage; do not interpret this test as proof of those variants.

## References

- [XboxDevWiki XBE](https://xboxdevwiki.net/Xbe)
- [XboxDevWiki XPR](https://xboxdevwiki.net/XPR)
- [Game Extractor XPR1 layout notes](https://www.watto.org/specs.html?specs=Archive_XPR_XPR1)
- [Cxbx-Reloaded XBE structures](https://github.com/Cxbx-Reloaded/Cxbx-Reloaded/blob/master/src/common/xbe/Xbe.h)
- [OfficialTeamUIX converter repository](https://github.com/OfficialTeamUIX/UIX-Skin-Collection)

# DMG Reader Fixtures

`udif-zlib-mbr-fat.dmg` is a synthetic UDIF v4 image created from the
project-owned files in `../inputs/` by pydmg 0.1.3, an independent MIT-licensed
Python package backed by a Rust DMG/FAT implementation. It uses zlib-compressed
BLKX runs, an MBR, and a 32768-sector target. The output was independently
inspected and its file contents read back with pydmg before use as a Peare
Opener fixture. No pydmg source is included in Peare.

| File | Size | SHA-256 |
|---|---:|---|
| `udif-zlib-mbr-fat.dmg` | 20246 | `cdcb4d6d460f03c0f293b549f51e0f45b378b4e86947c5154d1b47e7234a37e1` |

The following five samples were generated independently with Apple's DiskImages
on macOS 27.2.1 from ArcForge's partitioned FAT12 `journal.img.gz` fixture.
ArcForge documents `hdiutil` verification and a full-sector compare after
converting each image back to raw. The source repository is MIT-licensed. The
expected partition hash below is from byte range 1,048,576..2,523,136 of the
decompressed 2,527,232-byte raw source (`journal.img.gz`, SHA-256
`9ae9ee201eaecc0db770f5ee191e7e150a2c580f03d31d3bace54d72c0444be5`).

Source: `https://github.com/stokaro/arcforge/tree/main/tests/fixtures/disk`
and `https://github.com/stokaro/arcforge/blob/main/docs/disk-images.md`.
No ArcForge reader or generator code is included in Peare.

| File | UDIF variant | Size | SHA-256 |
|---|---|---:|---|
| `udif-udro-stored.dmg` | UDRO, stored | 25230 | `23677ce8567ca3881217ad887f2400fd7b12c14db46cd2ac5490ce4c523144cf` |
| `udif-udzo-zlib.dmg` | UDZO, zlib | 5709 | `f426c4989467f984374d5fd4fc05d0cf077addbcdd9e5b2e1a392ce4e17aa07f` |
| `udif-udbz-bzip2.dmg` | UDBZ, bzip2 | 5990 | `75de9d0ccb77ea326a3d154a5c39fb2d9ae9869774b3f20988ce52e4fdbfe000` |
| `udif-ulmo-xz.dmg` | ULMO, XZ | 6144 | `d49f0529816469faed165362a8b637cd094a5ef6bbe4de74f67ec5f328f533d6` |
| `udif-ulfo-lzfse.dmg` | ULFO, LZFSE | 6144 | `8a12fddd17e354a94b000f477f5eaf3803cc2a209ea5e594752eb22852ed0a60` |

`udif-udco-adc.dmg` is the small real UDCO image from newtua-core's public
DMG tests. Its test source records that the ADC block came from `hdiutil
-format UDCO` and was checked byte-for-byte against `hdiutil convert -format
UDTO`. The upstream repository is pinned at commit
`86867411a075273811c89a55c0146137dc1a8aef` and licensed LGPL-3.0; this is
test data only, and no upstream implementation source is included.

Source: `https://github.com/new-the-unarchiver/newtua-core/tree/86867411a075273811c89a55c0146137dc1a8aef/tests/fixtures`.

| File | Producer / verification | Size | SHA-256 |
|---|---|---:|---|
| `udif-udco-adc.dmg` | Apple hdiutil UDCO; upstream test records UDTO byte comparison | 96458 | `fa5d28d497a5ab1063f946386280aec60c925f9de2a73585306bb7b60a91feb4` |

For all five, the independently established FAT partition is 1,474,560 bytes
with SHA-256 `7b690cc4399a18b732d4cb9fedcd3580aebf760847be7fa5bff939c7e9851200`.

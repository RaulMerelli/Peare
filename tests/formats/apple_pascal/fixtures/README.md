# Apple Pascal fixtures

CiderPress II 1.2.0 `cp2` created and tested all volumes using its `cdi`, `add`
and `test` commands. The inputs are project-owned files, not hand-built disk
structures. `--raw --no-strip-ext --strip-paths` preserves names and bytes.

- `blocks.po`: 140 KiB block-order image with `HELLO.TXT` from
  `tests/formats/dc42/payloads/HELLO.TXT`.
- `sectors.do`: 140 KiB DOS-order image with the same `HELLO.TXT` and
  `BIG.TEXT` from `tests/formats/xz/inputs/arm.bin`.
- `directory.po`: 800 KiB block-order image with 23 copies of `HELLO.TXT`
  named `FILE00.TXT` through `FILE22.TXT`, and `BIG.TEXT` from the same
  `arm.bin`. The directory entries cross a 512-byte block boundary.
- `../containers/nested.zip`: created with `cp2 cfa` and `cp2 add` from
  `blocks.po`.

The extracted bytes were compared with the source files. CiderPress II tested
all three volumes without failures. Peare's ABI tests independently compare
the file bytes and exercise nested opening.

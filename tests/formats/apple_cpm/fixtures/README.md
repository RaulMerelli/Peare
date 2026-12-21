# Apple II CP/M fixtures

CiderPress II 1.2.0 `cp2` created and tested these images using `cdi`, `add`
and `test`. The input files are project-owned. `--raw --no-strip-ext
--strip-paths` preserves names and bytes.

- `sectors.do`: 140 KiB DOS-order image. `HELLO.TXT` comes from
  `tests/formats/dc42/payloads/HELLO.TXT`; `LARGE.BIN` comes from
  `src/opener/fs/F2fsReader.cpp`.
- `small.po`: 140 KiB ProDOS-order image with the same `HELLO.TXT`.
- `blocks.po`: 800 KiB ProDOS-order image with 23 copies of `HELLO.TXT`,
  named `FILE00.TXT` through `FILE22.TXT`, plus `LARGE.BIN` from
  `src/opener/fs/F2fsReader.cpp` and `BIG.TEX` from
  `tests/formats/xz/inputs/arm.bin`. `LARGE.BIN` spans multiple directory extents.
- `../containers/nested.zip`: created with `cp2 cfa` and `cp2 add` from
  `blocks.po`.

The extracted bytes were compared with the source files. No directory or
allocation bytes were assembled by test code.

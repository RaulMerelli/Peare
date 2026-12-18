# SPIFFS fixtures

The input tree contained the repository's `README.md` as `readme.txt`,
`docs/development/ADDING_OPENER.md` as `nested/guide.md` and
`tests/formats/tar/fixtures/docs.tar` as `nested/archive.tar`.
The Markdown inputs used the Windows working-tree bytes. Expected SHA-256
values are recorded in `tests/test_spiffs_abi.py`.

| Image | Tool and settings |
| --- | --- |
| `esp-default.bin` | Espressif ESP-IDF v4.4.8 `spiffsgen.py`, size 0x40000, defaults |
| `esp-large-page.bin` | Same tool, size 0x80000, page 512, block 8192, name length 64, metadata length 8, aligned index tables |
| `esp-big-endian.bin` | Same tool, size 0x40000, big-endian, magic without length |
| `esp-no-magic.bin` | Same tool, size 0x40000, no magic |
| `mkspiffs-esp.bin` | mkspiffs 0.2.3 ESP-IDF Windows release, size 0x40000, page 256, block 4096 |

The mkspiffs release is from
[`igrr/mkspiffs`](https://github.com/igrr/mkspiffs/releases/tag/0.2.3).
Its unpack operation returned the three input hashes. `nested.tar` was made
with Windows bsdtar from `esp-default.bin`.

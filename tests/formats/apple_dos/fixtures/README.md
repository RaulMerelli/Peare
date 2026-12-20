# Apple DOS Fixtures

All disk images and the nested ZIP were created by the independent CiderPress
II 1.2.0 CLI (Apache-2.0) from project-owned input files. No bytes were
assembled by the test code.

- `dos32.do`: create a 35-track, 13-sector DOS 3.x image; add
  `tests/formats/apple_single/fixtures/sample-data.txt` and
  `docs/testing/EXT_WRITER_FEATURE_MATRIX.md`; set both files to DOS text.
- `dos33.do`: create a 35-track, 16-sector DOS image; add the same text files
  and `tests/formats/jffs2/fixtures/big-rtime.bin`; set the latter to DOS
  binary. Its binary load address and declared length are stored by CiderPress.
- `dos33.po`: create a 35-track, 16-sector DOS image in ProDOS block order and
  add the two text files.
- `dos33-32sector.do`: create a 50-track, 32-sector image with the two text
  files.
- `dos33-80track.do`: create an 80-track, 16-sector image with the two text
  files.
- `nested.zip`: create a ZIP with CiderPress II and add all five disk images.

The expected binary payload hash is from CiderPress II's normal extraction of
the DOS binary entry, which reads its address/length header. The text payload
hashes match the source files.

# Watford DFS Fixtures

All images were created by the independent `oaknut-dfs` 16.1.1 tool (MIT)
from project-owned payloads, then reopened and checked with that tool. The
fixture bytes were produced by the independent tool, not by test code.

- `watford40.ssd` and `watford80.ssd`: 40- and 80-track single-sided images.
- `watford40-interleaved.dsd` and `watford80-interleaved.dsd`: double-sided
  images with tracks interleaved by side.
- `watford40-sequential.dsd` and `watford80-sequential.dsd`: double-sided
  images with each side stored contiguously.
- `watford62.ssd`: one image with 62 files across both catalogue sections.
- Side 0 has `$.SMALL` and `A.LONG`; DSD side 1 has `$.SIDE2`. The 62-file
  image has `$.F00` through `$.F61`.

Payloads come from `tests/formats/apple_single/fixtures/sample-data.txt` and
`docs/testing/EXT_WRITER_FEATURE_MATRIX.md`; `SIDE2` is the small payload with
its bytes reversed. No copyrighted disk image is included.

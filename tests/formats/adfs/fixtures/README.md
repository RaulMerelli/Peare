# ADFS fixtures

Every disk image in this directory was created with the independent MIT-licensed
`oaknut-adfs` 16.1.1 tool. Peare source code and test code did not construct or
modify the image structures. The generator and installed tool were kept in the
ignored local `tmp` directory and are not project dependencies.

The images contain project-owned text payloads from
`tests/formats/apple_single/fixtures/sample-data.txt`, repeated for a file that
crosses tracks, plus `docs/testing/EXT_WRITER_FEATURE_MATRIX.md`. Each image has
root files and a nested directory with files. The `*-plus` images also contain
a filename longer than ten characters and ninety files to grow the Big root
directory beyond its initial allocation.

| Fixture | Independent tool format |
| --- | --- |
| `s.adf` | ADFS S, 160 KiB |
| `m.adf` | ADFS M, 320 KiB |
| `l.adf` | ADFS L, 640 KiB, double-sided interleaved |
| `l-sequential.adf` | ADFS L, 640 KiB, sides stored sequentially |
| `d.adf` | ADFS D, 800 KiB, old map and new directories |
| `e.adf`, `f.adf`, `g.adf` | New-map E, F and G |
| `e-plus.adf`, `f-plus.adf`, `g-plus.adf` | E+, F+ and G+ Big directories |
| `hard-8mb.dat` and `hard-8mb.dsc` | Independent 8 MiB zoned hard-disc image and geometry companion |

Fixtures are small, generated test media, not recovery images. The external
tool reopened each generated image and compared the payloads before they were
used as Peare tests.

# ReFS fixture

`win10-1803-refs3.4.raw.zst` is the compressed 2 GiB raw-disk fixture
`win10refsmini.raw`, from the `refs-secondary-pre314.tar.zst` archive in the
Zenodo dataset [ReFS filesystem images](https://doi.org/10.5281/zenodo.24747110).
The dataset is licensed CC BY 4.0. The archive was downloaded unchanged; its
MD5 was `bb86387b19aedc4b02fba66889180974`. Only this image was extracted.

The extracted raw image SHA-256 is
`4b05abcec17595c1ab2826b3d630b56539fa77e2f2966aa38483f80baf6b9341`.
The checked-in zstd fixture SHA-256 is
`7a8353f8bebf7a95cf728662561c4d4d9507e2f8c71610f42b660bae55bf32a3`.
The image identifies as ReFS 3.4 with 4 KiB clusters and CRC64 checksums.

`forefst` 1.15.0 was used as an independent local reference to inspect the
sample and derive expected paths, lengths, and payload hashes. It is not a
runtime dependency and none of its source is included. Its extraction reports
an unresolved sparse-hole check (exit status 2); expected payload hashes were
computed from the extracted byte streams and are tested independently through
Peare's public C ABI. This evidence validates only this sample and the reader
scope documented in [REFS.md](../../../../docs/formats/REFS.md), not every ReFS
3.4 feature or later ReFS version.

| Path | Size | SHA-256 |
|---|---:|---|
| `coucou/arg.txt` | 5 | `626ac1e7e116882fc175f4b18c1b3a02aa7be096bfa2b987c5b3ae3e87718f23` |
| `coucou/bat.txt` | 5 | `32764abe98a8e4aa529450c4b1f7e2c87330500739df8e7f910e23105a558e9b` |
| `coucou/ciao/bye.txt` | 11 | `d832f0ab85700dc42752d9cc15add59bee1bcc6a912ef386a612e02db339a97c` |
| `coucou/fsutil.txt` | 1060 | `d4a180781b44e83a8bb41dcf3e7435580f0c640abb3d1e0a86c601f5e1eb4d9d` |
| `System Volume Information/IndexerVolumeGuid` | 76 | `8405e15e7fea6da5aae01121b3f4bef03c341819821ee25513431a97a69b0d3c` |
| `System Volume Information/WPSettings.dat` | 12 | `56db43eb7249843de48da030b177ec87d3e091f79da75951ffb51b998f4c5e5c` |
| `test/aaa.txt` | 171 | `37fc25daa5cb33ff53154b1acf146bb5f901062b1ca465dadbd04b9d6771939a` |
| `test/intest/bbb.txt` | 239 | `ab33db79663f6e81037190d8a9bc8446ba1166dc415914de4ddcc794c8805578` |

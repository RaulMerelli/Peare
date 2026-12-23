# CSO and ZSO fixtures

These images contain only `../isz/inputs/fixture-payload.txt` and
`../xar/fixtures/store.bin`. The former is project-owned; the latter is BSD
3-Clause as documented in the XAR fixture record. The source ISO was produced with
PyCdlib 1.14.0 `pycdlib-genisoimage`, using ISO 9660, Joliet and UDF.
The compressed images were produced by maxcso 1.13.0 from that ISO.
No third-party source is included.

| Fixture | maxcso options |
| --- | --- |
| `cso1.cso` | `--format=cso1 --fast --block=2048` |
| `cso2-deflate.cso` | `--format=cso2 --only-zlib --block=16384` |
| `cso2-lz4.cso` | `--format=cso2 --only-lz4 --block=16384` |
| `zso.zso` | `--format=zso --fast --block=2048` |
| `iso9660.cso` | Same as `cso1.cso`, from an ISO without UDF |
| `nested.zip` | 7-Zip 19.00 ZIP containing `cso1.cso` |

The reference tool also decompressed each image to verify the original ISO.
The input ISO is reproducible and is not retained. See the
[ISZ input provenance](../isz/fixtures/README.md), [XAR fixture provenance](../xar/fixtures/README.md) and
[format specification](https://github.com/unknownbrackets/maxcso/blob/master/README_CSO.md).

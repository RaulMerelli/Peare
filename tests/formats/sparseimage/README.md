# Sparseimage Fixtures

The MIT-licensed [fstool](https://github.com/KarpelesLab/fstool) v0.6.1
(commit `fdf57b21e1a274790ead33df7191aa2cf6085833`) converted the existing
independent disk fixtures with `fstool convert INPUT OUTPUT.sparseimage`.
The Windows x86-64 release archive has SHA-256
`8B68DA5F101EA767A0B72771615DE92985846E4BAED5B1CF09A176CFBB7C3B7E`.
No fstool source is included in Peare.

| Fixture | Input | SHA-256 |
|---|---|---|
| `amiga.sparseimage` | `../amiga_rdb/fixtures/large-block.hdf` | `A2EF0002746FF433B67288079F138741FB01FB69E1B18522CCB9D23B29EF756D` |
| `minix.sparseimage` | `../minix/fixtures/v2-30.img` | `D6689BE3FC01DD946BDB3C6B568FF97AF1D0A1720B8BDF56E9FEF63E44C87173` |
| `ufs2.sparseimage` | `../../fixtures/ufs2/ufs2.raw` | `745E6991750FB2527368A1288532B0B1009C62151B5CAD121E7F73668048CDCC` |

The inputs' origins and redistribution terms are recorded in their fixture
READMEs. Amiga and MINIX are independently generated; UFS2 is from dfVFS
under Apache-2.0.

`extension.zip` contains `extension.sparseimage`, also made by fstool. Its
source was a 1009 MiB raw disk with the 512 bytes at offset 1024 of the MINIX
input repeated at each 1 MiB boundary, and zeros elsewhere. The source
payload was prepared outside the test; fstool created the image. The ZIP
keeps the large, mostly zero fixture small. Its SHA-256 is
`85C9EE05A6E2C6C5C04419C9C689000F3CBEBF4B6806C473D9F3CFE86BFCE24F`.

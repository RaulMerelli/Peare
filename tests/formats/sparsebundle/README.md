# Sparsebundle Fixtures

The independent [rhfs](https://github.com/vasi/rhfs) converter at revision
`8a7fdb0a394e56d989aa9f6f4eab47bc35d030ea` (BSD-2-Clause) converted the
existing disk images below using `rhfs convert --sparsebundle --band 1M`.
The Windows Ruby run used a binary-I/O portability shim for file modes only;
the converter produced the bundle layout and data. No converter code is
included in Peare. Band contents were compared against the input disk bytes,
including zero-filled holes. The generated `token` files are empty.

| Bundle | Input | Input SHA-256 |
|---|---|---|
| `amiga.sparsebundle` | `../amiga_rdb/fixtures/large-block.hdf` | `F5F5AC0562D5FDCD5ADD26E1700E5F4A621FFBF3CD179E71AD8D406DB8E7A614` |
| `minix.sparsebundle` | `../minix/fixtures/v2-30.img` | `1B9EC49BF8F2CC3D188B2E3C5C6A9C2F42268F653767971B540F59528CBBC199` |
| `ufs2.sparsebundle` | `../../fixtures/ufs2/ufs2.raw` | `EE5D99E5E60AA566B9E4DD0A5341C1E2B433CBBFCEBFFBDBF0AD2A3E2153CD67` |

The input origins and redistribution terms are recorded in the corresponding
fixture READMEs. The Amiga and MINIX inputs are independently generated;
the UFS2 input is from dfVFS under Apache-2.0. The Amiga and MINIX bundles
contain absent bands or short band tails. Tests compare against the original
input disks, not a Peare-generated image.

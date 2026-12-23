# NHD fixtures

The `blank`, `minix`, `ufs2` and `sasi-256` headers were created using the
independent 86Box `hdd_image_create` implementation at commit
`39586b174dfeb675269881f1738f425c1bd309ce`. A local standalone adapter supplied
file I/O. No 86Box source is included in Peare. The MINIX and UFS2 payloads were
copied verbatim from the [MINIX](../minix/README.md) and
[UFS2](../../fixtures/ufs2/README.md) fixtures.

`nhdgen-minix` and the three `sector-*` images use headers from the independent
98imgtools `nhdgen.py` at commit `6c7a82a68addc5be2d4291a4bc98046a647b6235`.
Their payload is the same MINIX image. `containers/nested.zip` contains
`minix.nhd`, packed with Windows bsdtar. The optional `PEARE_NHD_PC98_SAMPLE`
test uses a local FreeDOS(98) image; it is not redistributed.

| Fixture | SHA-256 |
|---|---|
| `blank.nhd` | `C4DE4709B62E7A30634314256821D38E024927BDF2D37031440CE35A9E28AFF0` |
| `minix.nhd` | `52229926C254731AF549D26483280B41A2BD73667A237A7C791402FFD6E48A4D` |
| `ufs2.nhd` | `36EEF08D8D681325E367C29A1A4BF1FD3C91662E5BE3E2B5291E6344EE6B4F50` |
| `sasi-256.nhd` | `4AB3137322B66F0F9678309AE0DFD87E22CAAFA0F8B8EC021735ED5CFCB58347` |
| `nhdgen-minix.nhd` | `77CE179D43503F585EBD2601F64C3065979CA9888ADF2BAD28213862D0AAB96B` |
| `sector-1024.nhd` | `54E97070426E2B5EFD28D26F2655D96747642C592CBFA421AAE17295F848682D` |
| `sector-2048.nhd` | `C15635246D779E1F1538738ED839CF9C5DBF86781E75EEA13D1E38B415B8CC58` |
| `sector-4096.nhd` | `16AF552F00658EF7C54FA7D255F7DF2BDDB07DC66A4BD9986EB8C0B8342CBBAB` |
| `nested.zip` | `6AF4D13D6181CDDD04E62026EB8C099809D8EFC36FC599706BAF6DEB87621696` |

# TI-TXT Fixtures

SRecord `srec_cat` 1.65.0 generated the fixtures from the project-owned
`docs/formats/LZ4_STREAM.md` and from its constant-data generator. The tool
package source, extraction method, and license are recorded in the Motorola
S-Record fixture README.

```text
srec_cat docs/formats/LZ4_STREAM.md -Binary -offset 0x1000 -o README-low.txt -TI-TXT -Execution_Start_Address 0x1000
srec_cat docs/formats/LZ4_STREAM.md -Binary -offset 0x1000 docs/formats/LZ4_STREAM.md -Binary -offset 0x2000 -o README-sparse.txt -TI-TXT -Execution_Start_Address 0x1000
srec_cat -generate 0xFFFF 0x10000 -constant 0xA5 -o top-address.txt -TI-TXT -Execution_Start_Address 0xFFFF
```

| Fixture | Address ranges | Bytes | SHA-256 |
|---|---|---:|---|
| `README-low.txt` | `0x1000` | 3,548 | `aa6b80685a2ec8ef1dbc456fc232ed706e370348c8f29e893e04c60d525c0a05` |
| `README-sparse.txt` | `0x1000`, `0x2000` | 7,093 | `bee8226303deda02df87b8f369eebcfe56e6d12d3e40532c722675a7ddeeabe0` |
| `top-address.txt` | `0xFFFF` | 14 | `a903526b86cb3045882130203d0197d7e4b43a7659711c665c77c00c54530080` |

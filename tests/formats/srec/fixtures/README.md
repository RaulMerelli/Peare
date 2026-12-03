# Motorola S-Record Fixtures

GNU Binutils `objcopy` 2.46.0.20260210 generated the address-width fixtures
from the project-owned `docs/formats/LZ4_STREAM.md`. SRecord 1.65.0 generated
the S5 and S6 count-record fixtures. The latter uses SRecord's constant-data
generator to produce 65,536 one-byte data records.

```text
objcopy -I binary -O srec -B i386 docs/formats/LZ4_STREAM.md LZ4-low.srec
objcopy -I binary -O srec -B i386 --change-addresses=0x10000 docs/formats/LZ4_STREAM.md LZ4-mid.srec
objcopy -I binary -O srec -B i386 --change-addresses=0x1000000 docs/formats/LZ4_STREAM.md LZ4-high.srec
srec_cat docs/formats/LZ4_STREAM.md -Binary -o LZ4-s5.srec -Motorola -Output_Block_Size 1 -Execution_Start_Address 0
srec_cat -generate 0 65536 -constant 0xA5 -o constant-s6.srec -Motorola -Output_Block_Size 1 -Execution_Start_Address 0
srec_cat docs/formats/LZ4_STREAM.md -Binary -offset 0x1000 docs/formats/LZ4_STREAM.md -Binary -offset 0x2000 -o LZ4-sparse.srec -Motorola -Execution_Start_Address 0
```

SRecord 1.65.0 Windows binaries were obtained from the EIDE external-tools
mirror at `https://em-ide.com/resource/srecord-1.65.0-win64.zip`. Peare
inspected the ZIP and extracted `srec_cat.exe` plus its adjacent runtime DLLs;
the tool ran without installation. The version and copyright were confirmed
with `srec_cat --version`. SRecord is distributed under GPL-3.0-or-later and
LGPL-3.0-or-later.

The source payload is 1,155 bytes with SHA-256
`a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294`.

| Fixture | Record family | Address | Bytes | SHA-256 |
|---|---|---:|---:|---|
| `LZ4-low.srec` | S1/S9 | `0x00000000` | 3,290 | `bc85515c9e0aab2c6a418f1299b4c18f5904d324de0d95cda7182e12a45f0341` |
| `LZ4-mid.srec` | S2/S8 | `0x00010000` | 3,438 | `2645cce84abbaf1b1f297d8024e504abf88278400e0d7b12040b6c2e8726dad9` |
| `LZ4-high.srec` | S3/S7 | `0x01000000` | 3,586 | `74da7e82d6599a77ba06f135f50bad93e82d226b56c30fd8f6b0ab717659fc76` |
| `LZ4-s5.srec` | S1/S5/S9 | `0x00000000` | 16,268 | `07f125f66aed8e8a0f929975f0fd602a392bac9bb3bd30d8741ec39b448a47cf` |
| `constant-s6.srec` | S1/S6/S9 | `0x00000000` | 917,604 | `90eca83f9d36921903fd939a9ca292095c28a7e29d8c1b482a28498882f9fac2` |
| `LZ4-sparse.srec` | S1/S5/S9 | `0x00001000`, `0x00002000` | 5,606 | `2e50e90f74e6b83ec0ee763e4238ebd5e564327af4ac3b9923db8e6624fcb125` |

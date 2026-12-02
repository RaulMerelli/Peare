# NARC fixtures

The three `.narc` files were created with the independent `ndspy` 4.2.0 package. The package is GPL-3.0-or-later; its source is not included in Peare. The files are synthetic test archives containing only the retained payloads below.

The named archives contain `root.txt`, `nested/leaf.txt`, and an empty `nested/empty.bin`. `narc-no-names.narc` contains the same payload data without filename entries. The big-endian fixture changes the NARC header beginning-endian marker and version while retaining the standard little-endian section data.

SHA-256 values for the generated archives:

| File | SHA-256 |
|---|---|
| `narc-little-endian.narc` | `B3A0BDE326C6A1A0F053ABC6B8C7B562D7B8AF5135F47D31370FF724535E94A2` |
| `narc-big-endian.narc` | `8BF839578ABA299DAD6F74D85BEC2F31401F1EEEF34FA2291CD94CED04BEA251` |
| `narc-no-names.narc` | `DF14DC4698D6380ED10221BC786BC2C1137508B4CB90FCE398D3ADDAA2129F2F` |

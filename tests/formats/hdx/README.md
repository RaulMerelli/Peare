# HDX fixtures

The headers and initial disk allocation were created by the independent 86Box
`hdd_image_create` implementation at commit
`39586b174dfeb675269881f1738f425c1bd309ce`. A local standalone adapter supplied
file I/O; unrelated image backends were disabled. No 86Box source is included in
Peare. `blank.hdx` used 4 cylinders, 4 heads and 17 sectors per track.

`minix.hdx` used 48 cylinders, 4 heads and 16 sectors per track. After creation,
the independently generated `../minix/fixtures/v2-30.img` was copied verbatim
into its payload at byte 40. See [MINIX provenance](../minix/README.md) for the
project-owned contents and tool details.

`ufs2.hdx` used 128 cylinders, 4 heads and 16 sectors per track, with
`../../fixtures/ufs2/ufs2.raw` copied into the payload. Its Apache-2.0 origin
is recorded in the UFS2 fixture documentation. `containers/nested.zip` contains
`minix.hdx`, packed with Windows bsdtar.

| Fixture | SHA-256 |
|---|---|
| `blank.hdx` | `3862462DF7D05AAE2947D47905F324ED3ED207D06663F6C201D636FA1140BD54` |
| `minix.hdx` | `0ABA342A6D82DB0311C4143AD874941122B58A878589F6346ACBE5CC6F24FBDC` |
| `ufs2.hdx` | `0A2B6FA7DF40045D71E409074D6C2A294101C6EA02F5F197CDAFF7F7971F406C` |
| `nested.zip` | `EB52E41B026FBEE741DF16EBD01C760383CFFEF94064F4FDF20CE31AC0759136` |

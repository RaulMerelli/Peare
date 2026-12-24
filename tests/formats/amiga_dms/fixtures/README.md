# Amiga DMS fixtures

These five archives are the self-authored test fixtures from `unarc-rs` 0.8.1,
distributed under MIT OR Apache-2.0. Their disk payloads contain only that
project's license text, its fixture `FILE_ID.DIZ`, generated text, and zero
bytes. No third-party disk contents are included.

The upstream fixture notes say `amitools` 0.8.1 `xdftool` created the OFS and
HD ADF source images, and a separate test packer produced the DMS archives.
The DMS packer source and the `unarc-rs` implementation are not included in
Peare. Upstream checked the archives with xDMS 1.3.2 and The Unarchiver 1.10.1
(the encrypted fixture was checked with xDMS). For Peare's ground-truth hashes,
xDMS 1.3.2 independently unpacked the committed fixtures during this change.

| File | Coverage | Size | SHA-256 |
| --- | --- | ---: | --- |
| `modes.dms` | All seven methods, solid state across tracks, HEAVY RLE on/off, banner, fake boot block and FILE_ID | 53,540 | `f96a70f38c6bf8fd795be47f2068a858b4da3251b41ee7a384ae30e14121ba25` |
| `hd.dms` | High-density disk, DEEP and HEAVY2 | 6,539 | `5334e88c1425bfba33fa14f82669879a3733d00e7b343448c860811d60278a81` |
| `ndos.dms` | Complete non-AmigaDOS DD image, HEAVY1, attached FILE_ID | 9,996 | `9b2b99a1e9c8d745aff31b30139e453666e3d915ccc3ac4b72ac63d99d135b4b` |
| `partial.dms` | Sparse tracks 0, 1 and 40, MEDIUM | 3,960 | `a5bea6017012e8e2a1d4523a453a4466ca69dce0a637553691c16acb34b02035` |
| `encrypted.dms` | HEAVY2 password `unarc`, encrypted banner and plain FILE_ID | 17,656 | `e3f3567276b5b8c62b667c545d3d5792acf44189d68c5f0b30f2ee82b05def1d` |

The independent xDMS 1.3.2 decoded-image SHA-256 values used by the ABI tests
are recorded there. The upstream fixture source is
[unarc-rs DMS test data](https://github.com/mkrueger/unarc-rs/tree/master/tests/dms).

# BlakHole Fixtures

`stored.bh`, `deflate.bh`, `encrypted-stored.bh`, and `encrypted-deflate.bh`
were created with the independent PowerArchiver Command Line (PACL) 7.00
writer, dated May 11, 2012.
The official download is digitally signed by ConeXware, Inc. Its bundled
license allows evaluation use; the archive files contain only the project-owned
text inputs in this directory, not PACL software or third-party data.

Commands, run from a staging directory containing only `root.txt` and
`nested/child.txt`; output archives were written outside that directory:

```text
pacomp -a -c0 -p -r <output.bh> *
pacomp -a -c2 -p -r <output.bh> *
pacomp -a -c0 -p -r -sbhfixture <output.bh> *
pacomp -a -c2 -p -r -sbhfixture <output.bh> *
```

PACL created explicit `nested/` directory entries and two file records. The
stored sample uses method 0, the compressed sample uses method 8 (Deflate), and
The password samples use methods 0 and 8 with the encrypted flag and a 12-byte
encryption header. The password is `bhfixture`. The ABI test checks both
payload sizes and SHA-256 values against the source text files.

| File | Size | SHA-256 |
|---|---:|---|
| `stored.bh` | 357 bytes | `a44a055c5ed6eaf9b21ed09a813f60a72e1449e737208071a76bdd46c03f04c0` |
| `deflate.bh` | 337 bytes | `490f68f6937fe4347b2b02bd977aa9c87922cdadb0f7a97988aaec997078e925` |
| `encrypted-stored.bh` | 381 bytes | `8e1ad61d9e4392089c5bd6567fb62a6f7a2080016e68d40b30389d325104ca1a` |
| `encrypted-deflate.bh` | 361 bytes | `b9fb78ecc08228beeb3eb31063062d277036222a27973ce9840aeb8170096ac8` |

The independent real-world sample at
<https://sembiance.com/fileFormatSamples/archive/blakHole/test.bh> was also
opened locally. Its redistribution terms are not established, so it is not
included. It has five files using method 8, including nested DOCX and ODT
containers; it is local validation evidence only.

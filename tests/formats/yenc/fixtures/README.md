# yEnc Fixtures

Both fixtures were generated with `node-yencode` 1.2.4, an independent CC0
encoder (`https://github.com/animetosho/node-yencode`). The package was used
outside the repository and is not included in Peare.

The input payload is the project-owned `docs/formats/LZ4_STREAM.md` as it
existed when these files were generated. `single.yenc` is one yEnc post.
`multipart.yenc` contains three consecutive articles for the same file. Each
article was independently decoded with `node-yencode` 1.2.4 and matched its
source slice; Peare's ABI tests also verify the reassembled file hash.

The 1,155-byte input SHA-256 is
`a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294`.

| Fixture | Bytes | SHA-256 |
|---|---:|---|
| `single.yenc` | 1250 | `6a3f61ab823e8b51e1eeb0fdfabe57792e53fd3c90c3684af6b6fc1ab4bc798a` |
| `multipart.yenc` | 1566 | `2c4ce2c9f51f1dbbb4221f4f9f258660939c31a3b6cc6afaa6e755dacdef08c8` |

# XXencode Fixture

Both fixtures were produced on 2026-12-03 by the independent `xxencode.c`
reference utility from `https://www.debath.co.uk/code/xxencode.c`. It was built
locally with MinGW GCC 15.2.0 for fixture creation only; no reference source or
binary is part of Peare.

The encoder input was `docs/formats/LZ4_STREAM.md`, passed as the payload source
with output name `payload.txt`. `translated-table.xxe` uses a non-default
translation alphabet. `classic.xxe` uses the standard alphabet with the
redundant table preamble removed. Both decode to the same 1,155-byte payload,
SHA-256 `a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294`.

`translated-table.xxe` is 1,724 bytes, SHA-256
`ccd67dd5aa09e18be75838f8c3027eea79c5355f0fd6e0ec7901e253ff83d6f3`.
`classic.xxe` is 1,649 bytes, SHA-256
`6f30a14259ad55710f17b6d7d1ab70c01bc177fdd742d59be0bcb6c884f21a76`.

The reference source identifies itself as a standard implementation but does
not include an explicit license notice. It is not redistributed here; the
fixture payload is project documentation.

# MacBinary

Peare detects MacBinary by validating the 128-byte header and the declared fork
ranges, not by filename. It reads MacBinary I, II, and III. Data and resource
forks are exposed as unchanged lazy ranges. The header, optional secondary
header, Get Info comment, and trailing bytes are also exposed separately.

Forks and optional sections begin on 128-byte boundaries. A final section may
end without its trailing alignment padding. Version II/III headers use the
CRC-16/XMODEM field; a zero CRC is accepted for compatibility, while a nonzero
CRC must match. MacBinary III also requires the `mBIN` signature. Legacy version
I has no reliable signature, so recognition uses conservative header and
payload-bound checks.

Names are decoded as MacRoman when the Qt codec is available. The file type and
creator remain in the raw header entry so the original metadata is preserved.
The Opener does not reconstruct host resource forks or Finder metadata.

The layout and version fields follow [Microsoft's MacBinary field description](https://learn.microsoft.com/en-us/openspecs/exchange_server_protocols/ms-oxcmail/ec1a8b63-ae1e-47d2-ba3e-473a4b27eb45)
and the [MacBinary format notes](https://ciderpress2.com/formatdoc/MacBinary-notes.html).
The ABI fixture was generated independently with macutils `macstream`; its
revision, command, and payload hash are in
`tests/formats/macbinary/fixtures/README.md`.

The committed fixture and ABI round-trip cover version I. Versions II and III
are parsed using their version fields, optional sections, CRC, and III signature;
no independent version II or III fixture is currently committed.

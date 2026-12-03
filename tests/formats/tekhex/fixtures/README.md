# Tektronix Extended HEX Fixtures

GNU Binutils `objcopy` 2.46.0.20260210 generated these fixtures. The low and
high address fixtures use the project-owned LZ4 stream format document as the
binary input. The sparse fixture converts the GNU Binutils-generated Intel
HEX fixture, which has two separated address ranges.

```text
objcopy -I binary -O tekhex docs/formats/LZ4_STREAM.md README-low.tek
objcopy -I binary -O tekhex --change-addresses=0x100000000 docs/formats/LZ4_STREAM.md README-high.tek
objcopy -I ihex -O tekhex tests/formats/ihex/fixtures/README-sparse-segments.hex README-sparse.tek
```

GNU Binutils is GPL-3.0-or-later; it was used only to generate fixtures. No
Binutils source is included. The source document payload is 1,155 bytes with
SHA-256 `a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294`.
The sparse fixture's two source segments are each 2,062 bytes with SHA-256
`84f1b1405488f766cfeae58d72cd7d73aef6d38654bb16887f13ef337fd659a0`.

| Fixture | Address ranges | Fixture bytes | SHA-256 |
|---|---|---:|---|
| `README-low.tek` | `0x0` | 2,898 | `c488a874cb2b9c177aaf21752fd6fc243ff38df4c5dc79caaa94d075e15e7497` |
| `README-high.tek` | `0x100000000` | 3,143 | `07af7ef2ea730bafabc19bb777af1787110836bfcb53279afa411c376097ec1f` |
| `README-sparse.tek` | `0x0`, `0x100000` | 9,993 | `019891a565532b427cd61bfd61f49bc2bae1bbe650df70518c916536ee7d57ff` |

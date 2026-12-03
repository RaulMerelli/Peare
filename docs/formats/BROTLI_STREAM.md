# Brotli Stream Reader

Peare reads standalone RFC 7932 Brotli streams stored as `.br` files. Brotli
streams have no magic signature, so standalone discovery requires the `.br`
extension. When Brotli data is nested in another container, the same extension
identifies the child stream.

The reader exposes one decoded file and rejects malformed, truncated, or
trailing input. The stream format has no checksum. Support covers the standard
RFC 7932 stream format.

The public ABI tests cover a standalone stream and a stream nested in ZIP. The
fixture provenance is recorded in `tests/formats/brotli/fixtures/README.md`.

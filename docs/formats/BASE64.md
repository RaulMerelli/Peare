# Base64

Peare reads RFC 4648 Base64 and Base64url streams from `.base64` and
`.base64url` files. It accepts correct padding or omitted padding, but rejects
whitespace, invalid characters, mixed alphabets, malformed padding, and
nonzero unused bits in the final quantum. These streams have no magic bytes, so
the explicit suffix selects the encoding only when the complete stream
validates; otherwise normal content detection continues. Base64url uses `-` and
`_` in place of `+` and `/`.

The reader exposes one decoded payload named `decoded.bin`. It does not infer a
filename or media type from the decoded bytes.

The decoding rules follow [RFC 4648](https://www.rfc-editor.org/rfc/rfc4648.html),
including its standard and URL-safe alphabets and canonical final-bit rules.

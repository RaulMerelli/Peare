# Base32

Peare reads RFC 4648 Base32 and Base32hex streams from `.base32` and
`.base32hex` files. It accepts correct padding or omitted padding, and accepts
upper- or lowercase alphabet letters. It rejects whitespace, invalid
characters, malformed padding, and nonzero unused bits in the final quantum.
The extension selects the alphabet because the two alphabets share letters
with different values. These streams have no magic bytes, so the explicit
suffix selects the encoding only when the complete stream validates; otherwise
normal content detection continues.

The reader exposes one decoded payload named `decoded.bin`. It does not infer a
filename or media type from the decoded bytes.

The decoding rules follow [RFC 4648](https://www.rfc-editor.org/rfc/rfc4648.html),
including the standard and extended-hex alphabets and canonical final-bit rules.

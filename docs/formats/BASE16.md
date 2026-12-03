# Base16

Peare reads RFC 4648 Base16 hexadecimal streams from `.base16` and `.hexbytes`
files. It accepts uppercase and lowercase digits. Input must contain an even
number of hexadecimal digits; whitespace and terminators are not accepted.
These streams have no magic bytes, so the explicit suffix selects the encoding
only when the complete stream validates; otherwise normal content detection
continues.

The reader exposes one decoded payload named `decoded.bin`. It does not infer a
filename or media type from the decoded bytes.

The decoding rules follow [RFC 4648](https://www.rfc-editor.org/rfc/rfc4648.html).

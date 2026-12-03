# Quoted-Printable

Peare reads RFC 2045 Quoted-Printable encoded bodies from `.qp` and
`.quoted-printable` files. The suffix selects this encoding only when the full
input is valid; recognized container signatures take precedence.

The reader decodes `=HH` octets, removes `=CRLF` soft line breaks, and preserves
hard CRLF line breaks. It requires CRLF line endings, limits encoded lines to
76 characters excluding CRLF, and rejects malformed escapes, raw control
bytes, and unencoded trailing spaces or tabs. It exposes one decoded payload
named `decoded.bin`. MIME headers and multipart message parsing are not part of
this reader.

The syntax follows [RFC 2045, section 6.7](https://www.rfc-editor.org/rfc/rfc2045.html#section-6.7).

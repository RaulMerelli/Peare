# Adobe ASCII85 Reader

Peare reads Adobe ASCII85 data through the public Opener ABI. It accepts both
the `<~...~>` wrapper and the PostScript filter stream form, which begins with
encoded data and ends at `~>`. Wrapped data is detected from its content; the
unwrapped filter form is detected by the `.a85` and `.ascii85` suffixes because
it has no opening signature.

The reader ignores the six whitespace characters defined by Adobe, decodes
`z` only between tuples, checks 32-bit tuple bounds, and validates final partial
tuples and the end marker. btoa framing, btoa's `y` shorthand, Z85, and raw
Base85 without Adobe's `~>` end marker are different inputs and are not
classified as Adobe ASCII85.

The fixture was generated with Python 3.12's standard-library `base64.a85encode`
from the project-owned [LZ4 stream reader document](LZ4_STREAM.md). Its exact
command and payload hashes are recorded in the fixture README.

Reference: [Adobe PostScript Language Reference, Third Edition, ASCII85
filters](https://www.adobe.com/jp/print/postscript/pdfs/PLRM.pdf#page=145).

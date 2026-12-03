# yEnc Reader

Peare reads yEnc 1.x data blocks embedded in article text. It ignores text
outside the blocks and exposes each decoded payload as a file resource.

The reader applies the yEnc byte transform and escape rule. It checks the
advertised decoded size against the data and validates `crc32` and `pcrc32`
when those values are present. A malformed block is rejected.

Multipart articles require a `=ypart` byte range. Peare combines parts only
when their ranges and numbering cover the complete advertised file without
gaps or overlaps. Otherwise it exposes the validated parts as separate
`.partNNN` resources; it does not mark those partial resources as nested files.
The legacy multipart form without `total=` is accepted, but completeness still
requires a contiguous range from byte 1 through the advertised file size.

The reader does not parse NNTP message headers, fetch articles, or remove NNTP
dot-stuffing. Those are transport concerns; input should contain the article
body after NNTP framing has been removed.

The format is described by the yEnc 1.3 draft, which also records the 1.0,
1.1, and 1.2 revisions. The draft identifies the encoding method as public
domain: <https://yence.sourceforge.net/docs/protocol/version1_3_draft.html>.

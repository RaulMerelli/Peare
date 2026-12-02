# AppleDouble

Peare recognizes AppleDouble header files by their content signature and reads
versions 1 and 2. The header uses the AppleSingle entry-table layout, but has a
distinct magic value. Its data fork is stored in a separate companion file and
is not part of this header. Peare does not locate or synthesize that companion.

The Opener exposes every entry stored in the header, including unknown IDs, as
an unchanged lazy byte range. The RFC specifies that the header does not
contain a data-fork entry. Peare also accepts a zero-length data-fork marker
emitted by CiderPress II and labels it `External Data Fork (empty marker)`; a
non-empty embedded data fork is rejected. Version 1 entry ID 100 is labeled
`Data Fork Pathname`; it is metadata, not the external data fork itself.

The signature, split data/header roles, and no-data-fork-entry rule are
documented in [RFC 1740, Appendix B](https://www.rfc-editor.org/rfc/rfc1740#appendix-B).
Version 1 and 2 fixtures were created with CiderPress II's independent
AppleDouble writer. Their payloads are project-owned text. The tool, operation,
and payload hashes are recorded in
`tests/formats/apple_double/fixtures/README.md`.

AppleDouble commonly appears as a companion metadata file, including names such
as `._name`; detection does not depend on a filename extension.

The public C ABI tests cover both versions and resource-fork byte preservation.

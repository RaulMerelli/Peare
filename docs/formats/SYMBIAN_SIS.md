# Symbian SIS and SISX

Peare detects SIS packages from their UID header, not their filename suffix.
It reads the legacy EPOC Release 3-5 and Release 6 layouts and the TLV-based
Symbian OS 9.x-and-later SIS layout commonly named `.sis` or `.sisx`.

The reader validates the UID checksum, bounds-checks fields and arrays, checks
optional controller/data CRCs, decompresses stored and RFC 1951 Deflate data,
and checks each modern file payload against its declared length and SHA-1. It
lists the payload files from install blocks and package logos. It follows
embedded controllers and sums their relative data indices. Language-specific
legacy file records are listed separately.

Install-time conditions are not evaluated. The reader lists payloads from all
conditional branches, because the target device and installer choices are not
available to the file reader. A `Null` operation is not a stored file and is
not exposed. Signature and certificate fields are retained in the original
package but are not parsed or cryptographically validated.

The public Opener ABI tests cover authentic EPOC Release 3-5 SIS packages,
independent `makesis` SIS packages, and modern SIS/SISX encoder samples. The
Release 6 parser follows the published layout, but no redistributable Release
6 fixture is currently in the test corpus. Fixture origins and redistribution
terms are recorded in
[`tests/formats/symbian-sis/fixtures/README.md`](../../tests/formats/symbian-sis/fixtures/README.md).

The modern layout follows the [Symbian OS v9.x SIS File Format Specification](https://www.cryer.co.uk/file-types/s/sis/softwareinstallsis.pdf).
The legacy layout follows [Alexander Thoukydides' SIS file format notes](https://thoukydides.github.io/riscos-psifs/sis.html).

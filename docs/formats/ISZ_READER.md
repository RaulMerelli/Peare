# ISZ Reader

Peare reads version 1 UltraISO compressed ISO images through the Opener. It
exposes files from ISO 9660 and UDF images. Chunk data supports stored, zlib,
BZip2, and all-zero blocks. BZip2 chunks use UltraISO's `ISz` prefix. Split sets
support `.isz`/`.i01` naming and numbered `.partNN.isz` names, up to the format's
99-segment limit.

AES-128, AES-192, and AES-256 images are supported when the caller provides the
password through the Opener API. The key is the UTF-8 password bytes, truncated
or zero-padded to the AES key size. AES is applied to complete 16-byte blocks of
each stored chunk; an incomplete final block remains unchanged. The reserved
legacy password mode (ID 1) is rejected.

The public ABI tests verify all four chunk methods, AES-128/192/256, rejection
of missing and incorrect AES passwords, and a four-segment split set against
the original input payloads. The AES behavior follows UltraISO-produced
fixtures; the public specification describes CBC, while the independent
libMirage reader and UltraISO-generated fixtures establish ECB behavior.

## Format References

- EZB Systems, [ISZ File Format Specification 1.00](https://www.ezbsystems.com/isz/iszspec.txt)
- EZB Systems, [UltraISO command-line options](https://ultraiso.com/cmdline.htm)
- CDEmu libMirage, [ISZ filter](https://github.com/cdemu/cdemu/blob/master/libmirage/filters/filter-isz/filter-stream.c), consulted as a behavioral reference; no code was copied
- `isz-tool`, [source repository](https://github.com/oserres/isz-tool), consulted and used as a temporary test oracle; no code was copied

Fixture origins and independent verification are recorded in
[`tests/formats/isz/fixtures/README.md`](../../tests/formats/isz/fixtures/README.md).

# ISZ Fixtures

These ISZ v1 fixtures were created with the official UltraISO 9.76 evaluation
program from the project-owned inputs in `../inputs`. The ISO images contain
only those inputs. No third-party source code or copyrighted disc content is
included.

| Fixture | ISZ data methods | Input | Rights |
|---|---|---|---|
| `ultraiso-zlib.isz` | One zlib chunk | `fixture-payload.txt` | Peare project-owned text |
| `ultraiso-zlib-multichunk.isz` | Two zlib chunks | `random.bin` | Peare-generated random bytes |
| `ultraiso-bzip2-zero-chunks.isz` | One BZip2 chunk and two zero chunks | `zero.bin` | Peare-generated zero bytes |
| `ultraiso-stored-chunks.isz` | One zlib chunk and six stored chunks | `raw-large.bin` | Peare-generated random bytes |
| `ultraiso-aes128.isz` | AES-128; password `test1234` | `raw-large.bin` | Peare-generated random bytes |
| `ultraiso-aes192.isz` | AES-192; password `test1234` | `raw-large.bin` | Peare-generated random bytes |
| `ultraiso-aes256.isz` | AES-256; password `test1234` | `raw-large.bin` | Peare-generated random bytes |
| `ultraiso-split.isz` + `.i01`-`.i03` | Four-segment split set | `raw-large.bin` | Peare-generated random bytes |
| `ultraiso-udf.isz` | UDF filesystem with zlib chunk | `fixture-payload.txt` | Peare project-owned text |

UltraISO generated the ISO images and converted them to ISZ. The fixtures use
2048-byte sectors; data images use 512 KiB chunks. The multichunk fixtures use
zlib; the BZip2/zero fixture exercises UltraISO's `ISz` stream prefix and sparse
zero chunks; the stored fixture exercises incompressible sectors. The AES
fixtures use the same random source and UltraISO's AES-128/192/256 options. The
split fixture uses a 1,000,000-byte segment size. The UDF fixture was created
directly as a UDF volume. The independently maintained `isz-tool` was used only
as a temporary verification oracle for the unencrypted cases; its source is not
included in Peare. Every fixture is checked through the public Peare Opener ABI
against the original input payload.

## Source References

- EZB Systems, [ISZ File Format Specification 1.00](https://www.ezbsystems.com/isz/iszspec.txt)
- EZB Systems, [UltraISO command-line options](https://ultraiso.com/cmdline.htm)
- `isz-tool`, [source repository](https://github.com/oserres/isz-tool), GPL-3.0; used only outside the repository as a verification tool

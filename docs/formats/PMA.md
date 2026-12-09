# PMarc Archive Reader

Peare detects PMarc archives from their member headers and opens them through
the public Opener API. The reader shares the LHA header parser, but reports PMA
as a distinct container when every file member uses a PMarc method.

## Supported Variants

| Area | Supported coverage |
|---|---|
| Member methods | `-pm0-` stored, `-pm1-` and `-pm2-` compressed |
| Integrity | Member CRC-16 checked after extraction |
| Detection | Content-based; does not depend on `.pma` suffix |
| Self-extracting files | PMsfx/PMEXE executable wrappers are not PMA archives and are not claimed here |

Fixture-backed ABI checks cover all three methods with PMarc 1.24 and PMARC2
archives. The fixture source and payload hashes are recorded in
[`tests/formats/pma/fixtures/README.md`](../../tests/formats/pma/fixtures/README.md).

## References

- [PMARC package and format description](https://msxhub.com/PMARC)
- [Lhasa's PMarc compatibility notes and test corpus](https://github.com/fragglet/lhasa)
- [PMARC file extension overview](https://www.faq.msxnet.org/suffix.html)

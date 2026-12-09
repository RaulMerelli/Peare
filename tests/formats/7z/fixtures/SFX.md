# 7-Zip SFX Fixtures

These executable fixtures were assembled from official 7-Zip 19.00 (x64)
components and project-owned text payloads. The SFX module license and
redistribution terms are documented in the [7-Zip FAQ](https://www.7-zip.org/faq.html).

`7z-sfx.sfx` uses the official 186880-byte `7zCon.sfx` console module followed
by a 202-byte 7z archive. `7z.exe l -slt` confirms the archive offset is
186880. SHA-256:
`3b36c50ae65ae95f559b96ff72b3bd52bfb7678330c800c3928256da3a80ece6`.

`7z-sfx-gui.sfx` uses the official 205824-byte `7z.sfx` GUI module followed
by a 7z archive. `7z.exe l -slt` confirms the archive offset is 205824.
SHA-256:
`e38a57b2029356242afa2b1e67e5b28e342aa809de35126e004614b54a45887d`.

`7z-sfx-config.sfx` uses the console module, a UTF-8 installer configuration
block, then the 7z archive, following the 7-Zip SFX manual. The archive offset
is 186974. Peare reads the archive and does not execute SFX commands.
SHA-256:
`63cf66a424d1950908071053f03fd403462c5f617edea95dcdcea2ddb74e5d14`.

`7z-sfx-installer.sfx` uses `7zSD.sfx` from the official 7-Zip 19.00 LZMA SDK
package (`lzma1900.7z`), followed by the same configuration and archive. The
archive offset is 125022. The LZMA SDK is public domain; see the
[official SDK page](https://www.7-zip.org/sdk.html).
SHA-256:
`353b18b8fac135815199edb6c1c0bd3089c8b84720295a7af5524401acc22fd5`.

All archive members contain `fixture-payload.txt` from
`tests/formats/isz/inputs/`. The binaries were listed with the independent
7-Zip 19.00 executable.

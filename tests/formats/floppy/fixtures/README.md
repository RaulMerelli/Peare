# Floppy fixtures

- `FD14-Floppy.zip` — the **FreeDOS 1.4** 720K floppy set (GNU GPL / free).
  A ZIP of three real FAT12 floppy images; exercises ZIP -> floppy -> FAT ->
  directories -> DOS MZ executables. Source: https://www.freedos.org/

## Original File Hashes

The [oracle data](../oracles/7zip-19-original-file-hashes.json) supplies hashes for eight original executable files.
The tree manifest identifies these files as containers and omits their original-byte hashes.
On 2026-11-28, 7-Zip 19.00 x64 extracted the ZIP member and its FAT12 contents:

```text
7z x tests/formats/floppy/fixtures/FD14-Floppy.zip 720k/x86BOOT.img -otmp/gui-extraction-oracle -y
7z x tmp/gui-extraction-oracle/720k/x86BOOT.img -otmp/gui-extraction-oracle/filesystem -y
```

SHA-256 hashes came from the files that 7-Zip extracted, not from Peare output.
All 68 existing file hashes under `freedos` matched this independent extraction.
The oracle data records the other eight hashes and the source ZIP hash.
Tests use these fixed hashes without requiring an external reader in CI.

# 7-Zip SFX Reader

Peare opens 7-Zip archives embedded in Windows PE self-extracting executables.
It detects the PE and then validates a 7z signature header in the appended
data. The filename extension is not used for detection.

Supported layouts are the Windows GUI (`7z.sfx`) and console (`7zCon.sfx`)
modules, plus installer modules (`7zSD.sfx`) with the optional UTF-8
configuration block between the module and the 7z archive. The module is
treated as an opaque PE prefix. Peare does not execute it or run commands from
the configuration block. It opens the embedded 7z archive with the normal 7z
reader, including the archive's supported compression and encryption methods.

The 7-Zip manual documents the GUI, console, and installer SFX modules, and the
module/configuration/archive concatenation order:
[7-Zip SFX manual](https://7zip.bugaco.com/7zip/MANUAL/cmdline/switches/sfx.htm).
The archive signature header and its CRC and offset fields follow the
[7z format description](https://7zip.bugaco.com/7zip/7zFormat.txt).

Independent 7-Zip 19.00 listings and payload hashes for the console, GUI, and
configured layouts are recorded in
[`tests/formats/7z/fixtures/SFX.md`](../../tests/formats/7z/fixtures/SFX.md).
Public ABI coverage is in `tests/test_7z_sfx_abi.py`.

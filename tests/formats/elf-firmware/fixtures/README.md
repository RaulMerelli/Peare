# ELF firmware fixtures

`arm32.elf` and `aarch64.elf` are license-safe structural fixtures compiled
from `../source/firmware_fixture.c`. They are static executable ELF images with
program headers, load segments, and section tables. They are not vendor firmware.

The fixtures were built with Android NDK r26b, Clang/LLD 17.0.2, using
`--target=armv7a-linux-androideabi21` and `--target=aarch64-linux-android21`,
`-fuse-ld=lld -nostdlib -static -no-pie -Wl,-e,firmware_entry
-Wl,--build-id=none`. SHA-256:

| File | SHA-256 |
|---|---|
| `arm32.elf` | `38f0497639bee840ccb2253b2e1607a3ed86fa0552de60cadd52dc18f463ccb0` |
| `aarch64.elf` | `43871e5324ff153859322e6cc060f11d66c44ec18e0e9eeda5e6681ae8e6eb` |

The ELF64/`e_machine=40` case is a local authentic firmware sample and is not
redistributed. Set `PEARE_ELF64_ARM_LOCAL_SAMPLE` to run its optional ABI check.

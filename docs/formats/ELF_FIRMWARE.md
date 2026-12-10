# ELF Firmware Reader

Peare recognizes little-endian ELF firmware with ELF32/`EM_ARM` (40),
ELF64/`EM_AARCH64` (183), and the observed ELF64/`e_machine=40` combination.
The last combination is not the standard Arm ABI pairing. Peare uses `EI_CLASS`
to read the corresponding 32-bit or 64-bit structures and preserves the machine
value as found.

The reader validates the ELF header and bounds of program-header, segment,
section-header, and file-backed section data. It exposes the original ELF
header, program headers, segment bytes, section headers, and file-backed section
bytes through the Opener. `SHT_NOBITS` sections have no file payload. Extended
table counts are supported when the section-zero header provides them.

The reader does not load or execute firmware, relocate images, validate vendor
signatures, or interpret architecture-specific metadata. ELF64/`EM_ARM` is
identified as an observed variant, not certified as a conforming Arm ELF ABI.

License-safe compiler-produced fixtures cover ELF32/`EM_ARM` and
ELF64/`EM_AARCH64`. The observed ELF64/`e_machine=40` firmware sample remains
local because it is proprietary. See the [fixture notes](../../tests/formats/elf-firmware/fixtures/README.md).

## References

- [System V ELF Generic ABI](https://gabi.xinuos.com/elf/)
- [Arm ELF for the Arm Architecture](https://github.com/ARM-software/abi-aa/blob/main/aaelf32/aaelf32.rst)
- [Arm ELF for the Arm 64-bit Architecture](https://github.com/ARM-software/abi-aa/blob/main/aaelf64/aaelf64.rst)

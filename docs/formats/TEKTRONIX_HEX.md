# Tektronix Extended HEX Reader

Peare reads Extended Tektronix HEX records through the public Opener ABI. It
validates record lengths and checksums, reads data records at variable-width
addresses up to 64 bits, keeps sparse ranges separate, and exposes section,
symbol, and transfer-address records. Symbol blocks remain available as their
original text alongside parsed section and symbol entries.

The reader accepts data (`6`), symbol (`3`), and termination (`8`) records.
It rejects overlapping data, malformed fields, records after termination,
and missing termination records. Format detection uses record content, not a
filename suffix.

Fixtures were generated with GNU Binutils `objcopy` 2.46.0.20260210. Commands,
input sources, and hashes are recorded in
[`tests/formats/tekhex/fixtures/README.md`](../../tests/formats/tekhex/fixtures/README.md).

References: the [Texas Instruments Extended Tektronix object format
guide](https://downloads.ti.com/docs/esd/SLAU131L/Content/SLAU131L_HTML/hex_conversion_utility_description.html),
the [Tektronix Extended HEX record reference from
SRecord](https://srecord.sourceforge.net/reference-1.65.pdf#page=151), and
the [Tektronix 8540 symbol-block reference](https://bitsavers.trailing-edge.com/pdf/tektronix/85xx/8540/070-3939-00_8540_System_Users_Manual_OS40_Ver_1_Oct83.pdf#page=153).

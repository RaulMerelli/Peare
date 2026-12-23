# Legacy QEMU and UML COW

The Opener reads legacy `MOOO` copy-on-write disks, not QCOW or QED. It exposes
partitions or a whole logical disk. Reads use the sector bitmap and fall back to
the backing disk or zeroes. Allocated data and bitmap reads are bounds checked.

The reader handles UML versions 1, 2 and 3, including the historical 64-bit
version 3 layout, and QEMU version 2 with 32-bit or 64-bit structure padding.
QEMU and UML version 2 use different backing-name lengths. Version 1 uses the
byte order of its creating host. Version 2 and 3 fields are big-endian. The
recorded backing modification time is advisory; it is not proof of identity.

Local backing paths are resolved relative to the image. Supported local disk
formats can be used as backing; missing, circular, remote or excessively deep
chains fail. An image nested in another container cannot resolve external
backing files. No writes or repair are performed.

The [fixture record](../../tests/formats/cow/README.md) distinguishes QEMU
and UML tool evidence. The checked fixtures cover QEMU v2 and UML v3; older UML
layouts are implemented from the historical format definitions but lack a
separate retained fixture. Do not treat those layouts as independently tested.

# QEMU Enhanced Disk

The Opener reads QED as a logical disk and exposes its partitions, or the whole
disk if there is no partition table. Detection uses the `QED\0` signature.
The [QEMU specification](https://www.qemu.org/docs/master/interop/qed_spec.html)
defines cluster and table geometry, unallocated clusters, explicit zero clusters,
and backing files. Unknown incompatible feature bits are rejected. Dirty images
are checked for overlapping or invalid referenced ranges before use; the source
is never modified.

Local backing files may be relative or absolute. Raw backing is honored when
declared; QED chains and supported standalone QCOW, VDI, VHD, VHDX and VMDK backing
images are resolved locally. Missing, cyclic or overly deep chains fail. Nested
QED images cannot resolve external backing files. Network backends and formats
not supported by the backing readers are not supported.

The [fixture record](../../tests/formats/qed/README.md) identifies independent
QEMU outputs and source images. ABI tests compare logical disk contents and
filesystem payloads, exercise backing chains and nested images, and check errors.

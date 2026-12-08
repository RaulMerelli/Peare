# ACE Reader Fixture

`winappdbg-v1.6-solid.ace` is an ACE 2.0 solid archive from the public test
corpus maintained by the `droe/acefile` project. Its payload is the WinAppDbg
1.6 source distribution. The ACE archive's creator and exact creation command
are unknown. The archive header reports ACE version 2.0.

The sample comes from `droe/acefile-testdata` commit
`eb3ee7b1541a5d641fdfc115df06c3ba478e09e0`; the WinAppDbg source is from tag
`winappdbg_v1.6`, peeled to commit
`f5aa1123642e7340fe1ef6d02b2508f66f641055`.

The upstream fixture's SHA-256 is
`fd02926ad3503281032d6438d22e669b10373085cfdd82c49a909abb2b9ffd18`.
The BSD-3-Clause license notice for the WinAppDbg payload is included as
`LICENSE-WinAppDbg.txt`. `winappdbg-v1.6-solid.manifest.json` records the
independent `acefile` 0.6.15-dev reader's extracted paths, sizes, and
SHA-256 values. Peare's public ABI test compares every entry against it.

The reference reader and archive bytes were used only as a format reference
and test oracle. No `acefile` implementation source is included in Peare.

The separate CP437 filename sample from `droe/acefile-testdata` is not included
because its individual redistribution license is not established. Set
`PEARE_ACE_CP437_SAMPLE` to its local path to run that optional ABI check.

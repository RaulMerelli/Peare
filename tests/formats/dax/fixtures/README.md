# DAX fixtures

The images contain only the project-owned [text input](../../isz/inputs/fixture-payload.txt)
and the BSD 3-Clause [XAR fixture](../../xar/fixtures/README.md). No tool binaries
or third-party source code are distributed here.

The ISO source for `maxcso-v0.dax` was generated with PyCdlib 1.14.0
`pycdlib-genisoimage -quiet -no-pad -joliet -udf -volid PEARE_CSO` from those
two files. Maxcso 1.13.0 generated the DAX with `--format=dax --fast`.
The source ISO was independently decompressed and compared byte for byte.

`umdgen-v1-nc.dax` was generated from the same two input files by UMDGenCLI 1.1
with `create INPUT OUTPUT --dax --level 9 --nc 4-4,20-8 --padding none`.
Its verification and extraction commands confirmed the input payloads. The
image includes two non-compressed areas; its final frame is stored plain.

Tools: [maxcso](https://github.com/unknownbrackets/maxcso) and
[UMDGenCLI](https://github.com/quickstraw/UMDGenCLI). The generated ISO is not
retained. See the [DAX format notes](../../../../docs/formats/DAX.md).

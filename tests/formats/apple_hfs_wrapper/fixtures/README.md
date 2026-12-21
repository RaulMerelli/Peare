# HFS-wrapped HFS+ fixture

`wrapped.img.gz` contains a 16 MiB HFS wrapper with an embedded HFS+ volume.
The only file in the embedded volume is `Documents/HELLO.TXT`, copied from
`../../dc42/payloads/HELLO.TXT`. The classic wrapper's generated ReadMe and
desktop files were removed; a zero-filled file was allocated and removed to
overwrite the former ReadMe allocation. No Apple system files are included.

The wrapper was formatted with `newfs_hfs -w -v PeareWrapper` from
hfsprogs 540.1.linux3 (S.A.K. Windows build). The formatter used an empty
`hfsbootdata` file. CiderPress II 1.2.0 removed the wrapper files and overwrote
the freed allocation. HFS-Go at `c08afec0809d78929c2739e1f8510a542b0837db`
mounted the embedded volume and wrote the project-owned payload using its
public filesystem API. HFS-Go's `DumpHFS` independently extracted the file;
its SHA-256 matched the input. The image was compressed with `gzip -9 -n`.

Uncompressed SHA-256: `6141ca2d8168dab8a540fbde1d95c884a0c8c0dd1224b0c789b663cdedf50477`.
Compressed SHA-256: `bfd9ae8ccd952d81d8154dbf31fe406b0e15fe8575a1fd9e09f51a4f83e8de32`.
Payload SHA-256: `daa6131adee04ee0501094546f8e68676f38554cc1ff1c9385fd290f3fb95c7a`.

Tool sources: [S.A.K.](https://github.com/RandyNorthrup/S.A.K.-Utility/tree/main/tools/filesystem/hfsprogs),
[CiderPress II](https://github.com/fadden/CiderPress2),
[HFS-Go](https://github.com/ObsoleteMadness/HFS-Go).

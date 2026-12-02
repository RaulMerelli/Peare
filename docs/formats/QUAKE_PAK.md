# Quake PAK

Peare recognizes Quake PAK archives by the `PACK` signature, not by the filename extension. This is separate from Unreal Engine PAK, which uses a footer-based format.

The reader parses the little-endian directory offset and size from the 12-byte header. Each 64-byte directory record contains a 56-byte path, payload offset, and payload size. It exposes each stored payload unchanged and supports directory records that are not ordered by payload location.

The format does not define compression or per-entry checksums. Peare validates directory dimensions and every payload range before exposing entries. The reader does not claim support for non-standard extensions to Quake PAK.

## Writer

The `standard` writer creates empty or populated PAK files and supports recursive directory input. Updates support adding files, creating empty files, replacing payloads, renaming files or implicit directory prefixes, and deleting files or recursive implicit directories. Explicit empty-directory creation is not applicable because PAK stores files only; empty source directories are omitted. Entry paths must be safe printable ASCII and no longer than 56 bytes. Writes are staged and committed transactionally; existing entries are preserved unless the requested operation changes them.

References: [Quake II `qfiles.h`](https://github.com/id-Software/Quake-2/blob/master/qcommon/qfiles.h) and the [Quake PAK specification](https://six-of-one.github.io/quake-specifications/qkspec_3.htm).

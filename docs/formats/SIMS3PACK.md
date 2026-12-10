# The Sims 3 Package

Peare reads the outer `.Sims3Pack` container. It exposes each manifest-listed
file as an opaque resource and preserves the stored bytes. It does not interpret
the inner DBPF package or install content into The Sims 3.

The container has a length-prefixed `TS3Pack` signature, a 16-bit version, a
length-prefixed XML manifest, and an archive section. Each `PackagedFile`
provides a name, length, and offset relative to the beginning of that archive
section. Peare bounds-checks the manifest and every listed range. It rejects
absolute paths and parent-directory traversal. The documented `Crc` field is
not checked because its algorithm is unknown.

References:

- [Mod The Sims Sims3Pack format reference](https://db.modthesims.info/wiki.php?title=Sims_3:SIMS3PACK)
- [dade Sims 3 package API reference](https://dade.readthedocs.io/en/latest/api/sims3.html)
- [Independent Sims 3 package converter format notes](https://github.com/WretchedAbyss/sims3-Package_converter/blob/main/docs/FORMAT.md)

These references were used to establish the container layout. No third-party
implementation code is included in Peare.

The ABI test accepts an authentic local sample through
`PEARE_SIMS3PACK_SAMPLE`. No Sims 3 game content is distributed in this
repository. The test compares exposed member names and bytes with the ranges
declared by the sample's own XML manifest.

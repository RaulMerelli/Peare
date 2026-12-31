# WAD fixtures

- `e1m4.wad` — a single level from **FreeDoom** (freely redistributable).
  Source: https://github.com/freedoom/freedoom (levels/e1m4.wad); license:
  https://github.com/freedoom/freedoom/blob/master/LICENSE
- `e1m4-jaguar-lzss.wad` — generated from `e1m4.wad` with the independent
  Atari Jaguar LZSS WAD compressor at
  https://gist.github.com/DRKV333/4f2720c87986faa9c38de2623945addf
  (revision `d30b447a68433a5721da460a5f95d56da36de44f`). Only selected map
  lumps are compressed. This is a little-endian Doom WAD exercising the Jaguar
  LZSS lump codec; it is not an Atari Jaguar ROM dump.
- `doom64-n64-assets.wad` — generated with crustywad v0.4.9 from the same
  FreeDoom `e1m4.wad` as MAP01, DEMO1, a texture-namespace lump, and TITLEPIC,
  then encoded with the independent D64TOOL v1.1 release. Its decoder restored
  the full source WAD with the same SHA-256. Peare's public Opener ABI test
  separately compares all four restored lump payloads byte-for-byte, covering
  D64 and Jaguar LZSS dispatch. This synthetic fixture verifies codecs, not
  retail Doom 64 directory conventions or a cartridge dump. The tools were
  used only as fixture generators; none of their source is included.
- `gfx.wad` — Quake 1.06 shareware WAD2 sample. The local copy is extracted
  from `ID1/PAK0.PAK` in id Software's original shareware distribution. It is
  kept outside this repository. Mirror: https://ftp.gwdg.de/pub/misc/ftp.idsoftware.com/idstuff/quake/quake106.zip
- `decals.wad` — WAD3 sample from the GoldSrc viewer's test assets. The local
  copy is kept outside this repository.
  Source: https://github.com/urgorri/goldsrc-bsp-viewer/tree/main/docs/resources

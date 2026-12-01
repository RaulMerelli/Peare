# Unreal Engine PAK Reader

Peare opens Unreal Engine PAK archives through the Opener. It detects the
footer from file contents, so the file does not need a `.pak` suffix. PAK
archives are readable only; Peare does not create or update them.

## Supported Variants

| Area | Supported or verified coverage |
|---|---|
| Index versions | Fixture-backed layouts cover versions 0-12, including both v8 layouts and frozen and classic v9 indices. |
| Compression | Store, Gzip, Zlib, LZ4, and Zstandard. Fixture tests cover each method. |
| Encryption | AES-256 encrypted indices and members when the caller provides the raw key. |
| Names | UTF-8 directory names are verified with a native UE 5.8.2 v12 sample. Earlier versions use their encoded index strings. |

The v13 flat-directory parser has synthetic test coverage only. No stock Unreal
Engine v13 archive has verified it, so Peare does not claim standard v13
support. Oodle can be attempted with a compatible runtime library, but this
path has not been verified and is not a compatibility claim.

If an archive has no full directory index, Peare keeps names present in the
pruned directory index. It assigns opaque hash-based names to remaining files.
That path has no authentic fixture yet.

## Encrypted Archives

Pass the AES key through `peare_opener_set_password()` before opening the
archive. Use `aes:` followed by either 64 hexadecimal digits or the Base64
encoding of the 32-byte key. This is a raw AES-256 key, not an Unreal account
password. The ABI tests check valid keys, missing keys, and incorrect keys.

## Evidence

The public ABI tests cover legacy and modern indices, frozen v9, encrypted
indices and members, multi-block data, content-based detection, and a PAK
nested in ZIP. The UE 5.8.2 v12 sample also checks names and SHA-256 hashes for
all members. See [the test module](../../tests/test_unreal_pak_abi.py) and
[fixture provenance](../testing/SAMPLE_PROVENANCE.md#unreal-pak-reader-samples)
for the exact samples and their origins.

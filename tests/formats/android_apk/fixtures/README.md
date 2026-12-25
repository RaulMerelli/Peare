# Android APK signature fixtures

These small APKs contain a project-authored manifest and no third-party
payload. They were built with Android SDK Build Tools 36.1.0 (`aapt`,
`zipalign`, `keytool`, and `apksigner`). Signing keys are local test keys and
are not included. `apksigner verify` independently verified the valid samples.

| Fixture | Signing coverage | SHA-256 |
|---|---|---|
| `v2-rsa-sha256.apk` | v2, RSA PKCS#1 SHA-256 | `8b9b30be2b20874dd8b4ef1fe1610032e48a0a73498b832cab886666190946b9` |
| `v3-rsa-sha256.apk` | v2 and v3, RSA PKCS#1 SHA-256 | `7206ad70446b21a393421b54980dc23a924782dbb1130a794d0d7730fb6bdd62` |
| `v31-key-rotation.apk` | v2, v3, v3.1, RSA PKCS#1 SHA-256, two-certificate lineage | `68f8341371cfb22fe2d408247e4f11ebba4996fdfe521fe9d55892b75623adbf` |
| `v2-ecdsa-sha256.apk` | v2, ECDSA SHA-256 | `85555e8efc4cfb5672d500e2d676678febf138a665fd3de3ee4f4013f78d67f1` |
| `v2-v3-rsa-sha512.apk` | v2 and v3, RSA PKCS#1 SHA-512 | `3c59f88d792b360300d5440e1578f035a9a9fbdab1a02eadccaada8124c05801` |
| `v2-rsa-tampered-content.apk` | v2 RSA/SHA-256 with one stored APK byte changed after signing | `f7917cd98f1cfad52779196ebe1d3c12f0f72b6ab96942b3e2da4705bd8b1ae0` |

The tampered sample was copied from `v2-rsa-sha256.apk`, then Windows
`fsutil file setzerodata offset=49 length=1` changed one byte in the first
stored member. It is expected to open as an APK but fail content-digest
verification. Tests never modify fixtures.

The manifest source, generated unsigned APK, signing keys, and Android SDK
intermediates remain outside the repository. No third-party source or payload
is included. `apksigner verify` rejects the tampered APK; Peare's public ABI
test checks the more specific `invalid content digest` result.

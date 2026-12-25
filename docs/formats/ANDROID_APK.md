# Android APK Reader

Peare opens APK package contents and verifies APK Signature Scheme v2, v3,
and v3.1 signer signatures and content digests. This is signature
cryptographic integrity verification; it does not establish signer trust,
certificate validity dates, revocation status, or publisher identity.

## Verification

For each signer, Peare checks the signer public key against the first X.509
certificate, checks the signature over the exact encoded `signedData`, chooses
the strongest supported algorithm in the signing record, and recomputes the
APK content digest using the scheme's 1 MiB chunk construction. The digest
calculation covers the APK sections and patches the EOCD central-directory
offset to the start of the signing block, as required by the scheme.

APK Signature Scheme v3.1 uses the v3 signer structure in its distinct signing
block. Peare verifies its signature and digest and verifies each proof-of-
rotation link against the preceding certificate, then checks that the lineage
ends at the v3.1 signer certificate.

| Android algorithm ID | Algorithm | Backend coverage |
|---|---|---|
| `0x0101`, `0x0102` | RSA-PSS with SHA-256 or SHA-512; digest-sized salt | Windows CNG, Linux OpenSSL, Android JCA |
| `0x0103`, `0x0104` | RSA PKCS#1 v1.5 with SHA-256 or SHA-512 | Windows CNG, Linux OpenSSL, Android JCA |
| `0x0201`, `0x0202` | ECDSA with SHA-256 or SHA-512 | Windows CNG, Linux OpenSSL, Android JCA |
| `0x0301` | DSA with SHA-256 | Linux OpenSSL and Android JCA; Windows reports unsupported |

An unknown algorithm is reported as unsupported, not invalid. A supported
algorithm with a bad signature or content digest is reported invalid. Windows
does not currently verify DSA/SHA-256; it reports that backend limitation
without treating a valid DSA APK as corrupt.

## Evidence

The public ABI tests cover RSA/SHA-256, RSA/SHA-512, ECDSA/SHA-256, v2, v3,
v3.1 key rotation, a tampered payload, and the existing F-Droid APK when
provided through the optional environment variables. Fixture origins and
hashes are in [the fixture README](../../tests/formats/android_apk/fixtures/README.md).
The algorithm and digest rules follow the
[Android APK Signature Scheme v2 documentation](https://source.android.com/docs/security/features/apksigning/v2)
and the Android signing-certificate lineage format.

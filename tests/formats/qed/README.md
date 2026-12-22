# QED fixtures

QEMU `qemu-img` 10.0.0 created these images from project-owned MINIX fixtures.
The Windows binary was obtained from the independently packaged
[qemu-img 10.0.0 release](https://github.com/fdcastel/qemu-img-windows-x64/releases/tag/v10.0.0).
No QEMU source or binaries are included in Peare. The original MINIX image
provenance is in [MINIX](../minix/README.md).

| Image | Command (from the fixture working directory) |
|---|---|
| `fixtures/standard.qed` | `qemu-img convert -f raw -O qed v1-14.img standard.qed` |
| `fixtures/small.qed` | `qemu-img convert -f raw -O qed -o cluster_size=8192,table_size=4 v1-14.img small.qed` |
| `cases/small-empty.qed` | `qemu-img create -f qed -o cluster_size=4096,table_size=4 small-empty.qed 8M` |
| `cases/layered.qed` | `qemu-img convert -f raw -O qed -o cluster_size=8192,table_size=4 -B v1-14.img -F raw v2-30.img layered.qed` |
| `cases/chain.qed` | `qemu-img create -f qed -b small.qed -F qed chain.qed` |
| `cases/partitioned.qed` | `qemu-img convert -f raw -O qed ufs2.raw partitioned.qed` |
| `cases/zero-override.qed` | `qemu-img convert -f raw -O qed -o cluster_size=8192,table_size=4 -B v1-14.img -F raw zero-source.raw zero-override.qed` |
| `cases/raw-backed.qed` | `qemu-img create -f qed -o cluster_size=8192,table_size=4 -b v1-14.img -F raw raw-backed.qed 2M` |
| `cases/raw-named.qed` | `qemu-img create -f qed -b small.qed -F raw raw-named.qed` |

For `layered.qed`, `v1-14.img` and `v2-30.img` are the corresponding files
in `../minix/fixtures`. `chain.qed` and `layered.qed` need their named
backing files alongside them when copied for tests. QEMU `check` and
`compare` verified the layered image. `cases/nested.zip` was created with
7-Zip 19.00 from `fixtures/standard.qed`.
`partitioned.qed` uses the Apache-2.0 [UFS2 sample](../../fixtures/ufs2/README.md).
For `zero-override.qed`, `zero-source.raw` was created with `qemu-img create -f raw`
at 1572864 bytes. QEMU `map` reports explicit zero clusters, and `compare`
confirms the result despite the nonzero backing image.

| File | SHA-256 |
|---|---|
| `standard.qed` | `8f97e3af59844a38a9c39803c91fd7ff2b95244d261964664df26d76ee47d379` |
| `small.qed` | `547fefc516aa1c5cd869449667ae1c16add8fb5b0c97a2b5749e1de1ba710363` |
| `small-empty.qed` | `50beaadd0f1d8dbefbd8007e9461ab1139ce3f779a00e8ceb405b493c1a59cd9` |
| `layered.qed` | `957324a6135366d7ac0305ee1dbae23937297d052f49afe805791c9e8039a987` |
| `chain.qed` | `519b0bdf813053b778faa7f6a35b96f0f6406c4d8ac3c56482993dc9e178ed23` |
| `nested.zip` | `c293de65afda4d7c370e6412e2d6fb9e78aeaa27a2e6aa0807cdbfd5eb266c6d` |
| `partitioned.qed` | `c67d079750408c0a3668670eafa3db21b4032ed9b273a99fde284ed6007cc9fc` |
| `zero-override.qed` | `068a415858c98c6789d33343a13d3157744c68dcd541f130a40f703bfa0580b3` |
| `raw-backed.qed` | `9f51cefd38cb9bbad7a690ced08394486e09b13fbd8da57838f99caecc5de507` |
| `raw-named.qed` | `836433b9cf7162733b03a3f949d5e85d7f67bb64f50228995901111299b883a8` |

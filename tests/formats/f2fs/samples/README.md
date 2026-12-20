# F2FS sample

`f2fs.img.zst` is the unmodified compressed Fuchsia F2FS reader test image.
Source: [Fuchsia fixture](https://fuchsia.googlesource.com/fuchsia/+/refs/heads/compat/33/src/storage/f2fs_reader/testdata/f2fs.img.zst).
SHA-256: `a137d6e35821d6c7614a7fa6819077bba0deffa763bd7c5c03ea2ea4df84de60`.

The image was made with mkfs.f2fs and populated on a mounted filesystem by
the [upstream creation script](https://fuchsia.googlesource.com/fuchsia/+/refs/heads/compat/33/src/storage/f2fs_reader/scripts/mk_test_img.sh).
The script describes the files, sparse offsets and test key. The image is
redistributed under the [Fuchsia BSD license](https://fuchsia.googlesource.com/fuchsia/+/refs/heads/compat/33/LICENSE).
See `LICENSE` for the license text.

`f2fs-lz4.img.gz` is the [qnxprobe kernel LZ4 fixture](https://github.com/abrignoni/qnxprobe/blob/c6a41ebc0aca975044804401305bf9da083dc21e/tests/fixtures/f2fs-lz4.img.gz),
redistributed under the MIT license in `LICENSE.qnxprobe`.
SHA-256: `f46bca9ee053aeb21d05404af4c66944ff27accd7eed5773d549a70da779480c`.
The [upstream script](https://github.com/abrignoni/qnxprobe/blob/c6a41ebc0aca975044804401305bf9da083dc21e/tools/make_f2fs_kernel_fixtures.py)
creates the image with f2fs-tools and mounts it with Linux using LZ4. It trims
the unused zero tail before compression. The test restores the declared image
length and compares the two compressed files to the upstream kernel hashes:

| File | SHA-256 |
| --- | --- |
| compressible.bin | `503e89246b2e576eebb1b5e1e1fd88c01da992ee6eb33d5af4a807fedb51703b` |
| mixed.bin | `ffec5626adf602978c051e4c030012ed2066225e1fc8f5147992cf64ecbd86aa` |

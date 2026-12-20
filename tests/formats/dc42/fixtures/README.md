# Disk Copy 4.2 fixtures

Created with [CiderPress II 1.2.0](https://github.com/fadden/CiderPress2/releases/tag/v1.2.0)
`cp2`, using `cdi <image> <size> <filesystem>` followed by `add <image> HELLO.TXT`.
The only input file is `../payloads/HELLO.TXT`, a project-owned test payload.
The generated files contain no external disk content. CiderPress II `test`
reported no filesystem failures for each image.

| File | Size and filesystem | SHA-256 |
| --- | --- | --- |
| gcr400.image | 400 KiB, HFS, tags | `42a594f4b61bc2ba5d8e346a38f54cb1a2277c75fe63bfb63f71c8b418fb31ab` |
| gcr800.image | 800 KiB, ProDOS, tags | `decc128fea1b35c2244c93019a5037dd82fd1100d376fbfd355efde8f6d6c367` |
| mfm720.image | 720 KiB, ProDOS, no tags | `4441413fd134623761a828b41f4729686c6c9f87d304b375eec78dd8001e527b` |
| mfm1440.image | 1440 KiB, ProDOS, no tags | `4b808cc36a2577876bba8434ce8ee22fd8bb4ab0da6bc0c1dac7ff4832a97965` |

The tags are zero-filled. These fixtures do not establish nonzero tag handling
or support for the HFS filesystem inside the 400 KiB image.

# btoa reference fixtures

The files are unmodified copies from [libxad's autogen corpus](https://github.com/ashang/libxad/tree/dbe67a865207e49cd917ad9170a11b9eaa83998a/testfiles/ASCII/autogen).
The corpus [readme](https://github.com/ashang/libxad/blob/dbe67a865207e49cd917ad9170a11b9eaa83998a/testfiles/readme.txt)
describes its inputs as free or owner-permitted. The repository's
[COPYING](https://github.com/ashang/libxad/blob/dbe67a865207e49cd917ad9170a11b9eaa83998a/libxad/COPYING)
states GPL-2.0-or-later or, for some parts, LGPL-2.1-or-later. These
generated test payloads contain a greeting, zero bytes, and all byte values.

The corpus [generation script](https://github.com/ashang/libxad/blob/dbe67a865207e49cd917ad9170a11b9eaa83998a/testfiles/ASCII/autogen/runme)
invokes `btoa` and `btoa -o` on the corresponding input files. Its tool
version is not recorded. The suffixes identify the classic and version 5
outputs, respectively. Tests compare decoded bytes with the original inputs.

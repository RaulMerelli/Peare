# Quake PAK fixture

`quake-pak.pak` was created with the independent QuakePak utility from Mhatxotic/QuakePak, revision `aa3997532d47ab86331365de23de586567ac9027` (CC0-1.0), compiled with MinGW GCC 15.2.0. The utility source and executable are not part of this repository.

Command, run from this directory:

```text
qpak.exe p pak-list.txt quake-pak.pak
```

The archive contains `nested/repeated.txt` and an empty `empty.bin`. The source payloads are retained in `payloads/` for exact ABI comparisons.

SHA-256 of `quake-pak.pak`: `6B21D23C71BB3387C2E6D472EC84515B15106BA24F4F44EC8986404F1005994B`.

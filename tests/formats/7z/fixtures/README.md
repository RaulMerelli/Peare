# 7-Zip Fixtures

`explicit-directories.7z` was created with 7-Zip 19.00 from copies of
project-owned `README.md`, `Settings.ini`, and `COPYRIGHT.md` files. The archive
contains a root file, an empty directory, and nested directories with files.
7-Zip created it with `7z.exe a -t7z -mx=1 -r`.

`empty.7z` was created with 7-Zip 19.00 (x64), 2019-02-21, using
`7z.exe a -t7z empty.7z @empty-list.txt`. The input list was empty.
The archive contains no file payloads. `7z.exe l -slt empty.7z` reports
32 physical bytes, zero header bytes, zero blocks, and no entries.
SHA-256: `5bc3a0638e7c9286a5b28dd5f32cd096bf5dd9c56e2c45afbd5e27d5353ce4ba`.

The [7z format description](https://raw.githubusercontent.com/ip7z/7zip/main/DOC/7zFormat.txt)
defines the next header as optional. The expected empty tree comes from the
independent 7-Zip listing, not from a Peare-generated archive.

# BinHex Fixture

The four `.hqx` fixtures were created by the independent macutils `binhex`
utility at source revision `a5f3c9c937d2495041b63f154c493d257728d6de`, compiled
with MinGW GCC 15.2.0 in GNU C89 mode. The commands were `binhex -d
sample-data.txt`, `binhex -r sample-data.txt`, `binhex -d rle-input.txt`, and
`binhex -d empty-input.txt`. The fixtures cover data and resource forks, repeated
data for run-length decoding, and empty forks. The utility preserves payload LF
bytes.

| Fixture | SHA-256 |
| --- | --- |
| `binhex-4.0.hqx` | `6F7D5ECDEDD82746D4C832E6EEC4F3AA55B2BA524B1BD387DBDB4CE12D3454DF` |
| `binhex-4.0-resource.hqx` | `9A306487F343BEADD22978C343203B055F5563E7D7494A030909DEA58F251080` |
| `binhex-4.0-rle.hqx` | `3FAD0B78661DF6ACC7A6D5611DDD1391D0285E2F5E097738DC0253D0D2C712EC` |
| `binhex-4.0-empty.hqx` | `6EB1DC304453B230B3ED004BE8CAC9CA68DF4286FD10720E09C9EAD9684ACC69` |
| `sample-data.txt` | `A578379D8F6396077AA2616FE438C85F20BAA0FBFA7898771ADEE36E009AF963` |

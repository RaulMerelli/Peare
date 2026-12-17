# OS/2 PACK2 Reader

Peare reads IBM FTCOMP `fT19` and `fT21` streams inside OS/2 PACK2 bundles.
The opener exposes individual members through the public C ABI. PACK2 writing
is not supported.

## Verification

On 2026-12-17, 22 PC DOS 7 `fT21` bundles (373 members) and five OS/2 `fT19`
bundles (91 members) were compared with IBM `UNPACK2.EXE`. The ABI tests check
input hashes, member names and payload hashes. Path preservation was also
compared on the DOS1 and BITMAP bundles. This evidence does not establish
compatibility with every historical PACK2 variant.

The PC DOS 7 disks were obtained from the [PCjs disk collection](https://www.pcjs.org/software/pcx86/sys/dos/ibm/7.00/).
The OS/2 samples came from the local `OS2_CD_ROM/OS2IMAGE/DISK_10` collection;
its original provenance is unknown. IBM files are not included in this repository.

To repeat the ABI checks, set `PEARE_PACK2_PCDOS7_SAMPLES` to the directory
containing `disk2` through `disk5`, and `PEARE_PACK2_OS2_SAMPLES` to the
directory containing the five OS/2 bundles. Then run:

```text
python -m pytest -p no:cacheprovider tests/test_os2_pack2_abi.py -q
```

Cases without a configured sample directory are skipped.

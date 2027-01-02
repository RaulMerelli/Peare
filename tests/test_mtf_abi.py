"""Exercise Microsoft Tape Format through the public Opener ABI."""

import os
import zipfile
from pathlib import Path

import pytest


SAMPLE = os.environ.get("PEARE_MTF_SAMPLE")
EXPECTED = {
    "C:/Documents and Settings/Ann/My Documents/report.txt":
        (158, "afc11e45eb009919c656d1d272fecc2ffe015560f3c39f98fff890cae38206b0"),
    "C:/Documents and Settings/Ann/My Documents/table.csv":
        (1730, "3ce0d92f648c90a052023084630d193a94229e8dcdac1f17ebbd9e1a7ad46637"),
    "C:/Documents and Settings/Ann/My Documents/My Pictures/card.png":
        (6104, "d8563c99848cc1cfd899793e1092fb37ac39d9894c6974c94e7496576b972f2e"),
    "D:/Projects/PEEK-7Q4.txt":
        (53, "b019443c85c157177598f3dc08b71b3d00f0f19dbbe20f742f5d77c297830817"),
}


def _assert_sample(opener):
    assert opener.container_format() == "MTF"
    rows = opener.normalized_tree(recurse_containers=False)
    assert {row["path"]: (row["size"], row["sha256"]) for row in rows} == EXPECTED


@pytest.mark.skipif(not SAMPLE, reason="set PEARE_MTF_SAMPLE to a local MTF sample")
def test_mtf_public_abi_golden_sample(peare_lib):
    with peare_lib.open_file(SAMPLE) as opener:
        _assert_sample(opener)
        assert opener.read_member_bytes("report.txt")


@pytest.mark.skipif(not SAMPLE, reason="set PEARE_MTF_SAMPLE to a local MTF sample")
def test_mtf_nested_dispatch_from_zip(peare_lib, tmp_path):
    archive = tmp_path / "mtf-in-zip.zip"
    with zipfile.ZipFile(archive, "w", compression=zipfile.ZIP_STORED) as output:
        output.write(SAMPLE, "backup.bkf")
    with peare_lib.open_file(str(archive)) as opener:
        assert opener.container_format() == "ZIP"
        rows = opener.normalized_tree(recurse_containers=True)
        nested = {
            row["path"].removeprefix("backup.bkf/"): (row["size"], row["sha256"])
            for row in rows if row["path"].startswith("backup.bkf/")
        }
        assert nested == EXPECTED


@pytest.mark.skipif(not SAMPLE, reason="set PEARE_MTF_SAMPLE to a local MTF sample")
@pytest.mark.parametrize("offset", [50, 1024 + 50, 4204 + 20])
def test_mtf_rejects_corrupt_descriptor_and_stream_checksums(peare_lib, tmp_path, offset):
    data = bytearray(Path(SAMPLE).read_bytes())
    assert offset < len(data)
    data[offset] ^= 0x01
    path = tmp_path / "checksum-corrupt.bkf"
    path.write_bytes(data)
    assert peare_lib.open_file(str(path)) is None


@pytest.mark.parametrize("data", [b"", b"TAPE" + bytes(48), b"TAPE" + bytes(90)])
def test_mtf_rejects_truncated_or_invalid_tape_headers(peare_lib, tmp_path, data):
    sample = bytearray(data)
    if len(sample) >= 86:
        sample[84:86] = b"\x00\x00"
    path = tmp_path / "malformed.bkf"
    path.write_bytes(sample)
    assert peare_lib.open_file(str(path)) is None

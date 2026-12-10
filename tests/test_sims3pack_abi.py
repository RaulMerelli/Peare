"""Check Sims3Pack container members through the public Opener C ABI."""

import hashlib
import os
import struct
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path

import pytest


SAMPLE = os.environ.get("PEARE_SIMS3PACK_SAMPLE")


def _manifest_members(data):
    assert len(data) >= 17
    signature_length = struct.unpack_from("<I", data, 0)[0]
    assert signature_length == 7
    assert data[4:11] == b"TS3Pack"
    manifest_length = struct.unpack_from("<I", data, 13)[0]
    manifest_start = 17
    archive_start = manifest_start + manifest_length
    assert archive_start <= len(data)
    root = ET.fromstring(data[manifest_start:archive_start])
    assert root.tag == "Sims3Package"
    expected = Counter()
    for item in root.iter("PackagedFile"):
        name = item.findtext("Name")
        offset = int(item.findtext("Offset"), 0)
        length = int(item.findtext("Length"), 0)
        start = archive_start + offset
        end = start + length
        assert name
        assert start >= archive_start and end <= len(data)
        expected[(name.replace("\\", "/").split("/")[-1], length,
                  hashlib.sha256(data[start:end]).hexdigest())] += 1
    return expected


@pytest.mark.skipif(not SAMPLE, reason="Set PEARE_SIMS3PACK_SAMPLE to an authentic local sample")
def test_sims3pack_members_match_manifest_through_public_abi(peare_lib):
    sample_path = Path(SAMPLE)
    original = sample_path.read_bytes()
    expected = _manifest_members(original)
    opener = peare_lib.open_file(str(sample_path))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        assert opener.container_format() == "SIM3PACK"
        rows = opener.normalized_tree(include_resource_type=True)
        actual = Counter()
        for row in rows:
            if row["resource_type"] != "SIMS3PACK_FILE":
                continue
            data = opener.read_member_bytes(row["path"], max_size=len(original))
            actual[(row["path"].split("/")[-1], len(data),
                    hashlib.sha256(data).hexdigest())] += 1
        assert actual == expected


def test_sims3pack_detection_rejects_unrelated_fixture(peare_lib):
    sample_path = Path(__file__).parent / "formats" / "qualcomm-sbl1" / "fixtures" / "sbl1-unsigned.mbn"
    opener = peare_lib.open_file(str(sample_path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "SBL1"

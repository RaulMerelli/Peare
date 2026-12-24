import hashlib
from pathlib import Path

import pytest

from conftest import ROOT


FIXTURES = ROOT / "tests" / "formats" / "amiga_dms" / "fixtures"
DISK_HASHES = {
    "modes.dms": "db85e8deec00b162ef03e824407136d6fb12ee3142cec82940597084f8c6b866",
    "hd.dms": "f046d0edb300153f36de8546666edbfc8cb9985043162fb3c7a470fcbc44baaf",
    "ndos.dms": "3e058128dbe1c259a25c2f0612b6009bf3f0f355d51038fa28f74b42b9f108dd",
    "encrypted.dms": "db85e8deec00b162ef03e824407136d6fb12ee3142cec82940597084f8c6b866",
}
PARTIAL_TRACK_HASHES = {
    "Track 00.bin": "5fb81144372cb4f00f70c1c8ab651ddb20c7c210e342f4a9be441b21941c633a",
    "Track 01.bin": "5309e677c79cffae49a65728c61b436d3cdc2a2bab4c81bf0038415f74a56880",
    "Track 40.bin": "b91e8befa0cbd09599cc459c1f8dbfcad0dbce6e6c4cedf5831c477acdd6df3e",
}


def _image_row(opener):
    rows = opener.normalized_tree(recurse_containers=False, include_resource_type=True)
    images = [row for row in rows if row["resource_type"] == "DMS_DISK_IMAGE"]
    assert len(images) == 1
    return images[0]


@pytest.mark.parametrize("name,expected_hash", DISK_HASHES.items())
def test_dms_methods_and_disk_variants_match_xdms(peare_lib, name, expected_hash):
    sample = FIXTURES / name
    opener = peare_lib.open_file(str(sample), password="unarc" if name == "encrypted.dms" else None)
    assert opener is not None, name
    with opener:
        assert opener.container_format() == "AMIGA_DMS"
        image = _image_row(opener)
        payload = opener.read_member_bytes(image["path"].split("/")[-1])
        assert len(payload) == image["size"]
        assert hashlib.sha256(payload).hexdigest() == expected_hash


def test_dms_partial_archive_exposes_only_present_tracks(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "partial.dms"))
    assert opener is not None
    with opener:
        rows = opener.normalized_tree(recurse_containers=False, include_resource_type=True)
        tracks = {row["path"]: row for row in rows if row["resource_type"] == "DMS_TRACK"}
        assert set(tracks) == set(PARTIAL_TRACK_HASHES)
        for name, expected_hash in PARTIAL_TRACK_HASHES.items():
            payload = opener.read_member_bytes(name)
            assert len(payload) == 11264
            assert hashlib.sha256(payload).hexdigest() == expected_hash
        assert not any(row["resource_type"] == "DMS_DISK_IMAGE" for row in rows)


def test_dms_encrypted_requires_correct_password(peare_lib):
    sample = FIXTURES / "encrypted.dms"
    missing = peare_lib.open_file(str(sample))
    assert missing is None
    assert "password" in peare_lib.status_message(peare_lib.last_open_status).casefold()
    wrong = peare_lib.open_file(str(sample), password="wrong")
    assert wrong is None
    assert "password" in peare_lib.status_message(peare_lib.last_open_status).casefold()
    opener = peare_lib.open_file(str(sample), password="unarc")
    assert opener is not None
    with opener:
        assert opener.container_format() == "AMIGA_DMS"


def test_dms_disk_image_dispatches_as_nested_amiga_floppy(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "modes.dms"))
    assert opener is not None
    with opener:
        rows = opener.normalized_tree(max_depth=3)
        assert any(row["path"].endswith("/FILE_ID.DIZ") for row in rows)
        assert any(row["path"].endswith("/LICENSE") for row in rows)
        assert any(row["path"].endswith("/lines.txt") for row in rows)

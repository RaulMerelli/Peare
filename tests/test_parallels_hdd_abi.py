"""Exercise Parallels HDD through the public Opener ABI."""

import os
from pathlib import Path
import shutil

import pytest

from test_callback_source_abi import _find_resource


FIXTURES = Path(__file__).parent / "formats" / "parallels" / "fixtures"
RAW = Path(__file__).parent / "formats" / "minix" / "fixtures" / "v1-14.img"
DATA_SAMPLE = FIXTURES / "qemu-minix-v1-14.hdd"
SAMPLE = os.environ.get("PEARE_PARALLELS_HDD_SAMPLE")


def test_parallels_hdd_qemu_roundtrip_bytes(peare_lib):
    opener = peare_lib.open_file(str(DATA_SAMPLE))
    assert opener is not None
    with opener:
        assert opener.container_format() == "PARALLELS_HDD"
        assert opener.read_member_bytes("Whole disk") == RAW.read_bytes()


def test_parallels_hds_extent_name_uses_content_detection(peare_lib, tmp_path):
    extent = tmp_path / "root.hds"
    shutil.copyfile(DATA_SAMPLE, extent)
    opener = peare_lib.open_file(str(extent))
    assert opener is not None
    with opener:
        assert opener.container_format() == "PARALLELS_HDD"


def test_parallels_hdd_qemu_positioned_reads(peare_lib):
    expected = RAW.read_bytes()
    opener = peare_lib.open_file(str(DATA_SAMPLE))
    assert opener is not None
    with opener:
        resource, size = _find_resource(opener, "Whole disk")
        try:
            assert size == len(expected)
            for offset in (0, 511, 512, 65531, size - 519):
                length = min(519, size - offset)
                assert peare_lib.read_resource(resource, offset, length) == expected[offset:offset + length]
        finally:
            opener._L.peare_resource_destroy(resource)


@pytest.mark.skipif(not SAMPLE, reason="set PEARE_PARALLELS_HDD_SAMPLE to a local Parallels image")
def test_parallels_hdd_extended_empty_guest_abi(peare_lib):
    opener = peare_lib.open_file(SAMPLE)
    assert opener is not None
    with opener:
        assert opener.container_format() == "PARALLELS_HDD"
        resource, size = _find_resource(opener, "Whole disk")
        try:
            assert size == 64 * 1024 * 1024 * 1024
            for offset in (0, 511, 512, 1024 * 1024, size - 512):
                assert peare_lib.read_resource(resource, offset, min(512, size - offset)) == bytes(
                    min(512, size - offset)
                )
        finally:
            opener._L.peare_resource_destroy(resource)

"""Verify Apple DOS images and file reads through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import pytest

ROOT = Path(__file__).parent / "formats" / "apple_dos"
PAYLOADS = {
    "EXT_WRITER_FEATURE_MATRIX.MD": "8a9c25b7106e87038062a9e0fb93b165a1803ef1de64ba78b9ff5861b4686d07",
    "SAMPLE-DATA.TXT": "8f691debcebb91b2eda80a507d300b25ef73233d4ec18fb0df2f1ebc9f9e7180",
    "BIG-RTIME.BIN": "c67bde25704fac06c82bfd8b54ef012fe9fd88df336e354efd26d96a6a84076a",
}


@pytest.mark.parametrize("image", (
    "dos32.do", "dos33.do", "dos33.po", "dos33-32sector.do", "dos33-80track.do",
))
def test_apple_dos_versions_orders_and_renamed_detection(peare_lib, image, tmp_path):
    source = ROOT / "fixtures" / image
    renamed = tmp_path / "disk-image-without-extension"
    shutil.copyfile(source, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "APPLE_DOS"
        rows = {r["path"]: r for r in opener.normalized_tree()}
        expected_names = ("SAMPLE-DATA.TXT", "EXT_WRITER_FEATURE_MATRIX.MD")
        if image == "dos33.do":
            expected_names += ("BIG-RTIME.BIN",)
        for name in expected_names:
            assert rows[name]["sha256"] == PAYLOADS[name]
        assert rows["EXT_WRITER_FEATURE_MATRIX.MD"]["size"] == 32777
        if image == "dos33.do":
            assert rows["BIG-RTIME.BIN"]["size"] == 480
        if image == "dos33-32sector.do":
            assert rows["SAMPLE-DATA.TXT"]["size"] == 28
        if image == "dos33-80track.do":
            assert rows["EXT_WRITER_FEATURE_MATRIX.MD"]["size"] == 32777


def test_apple_dos_long_file_random_reads(peare_lib):
    from test_callback_source_abi import _find_resource

    opener = peare_lib.open_file(str(ROOT / "fixtures" / "dos32.do"))
    assert opener is not None
    with opener:
        entry, size = _find_resource(opener, "EXT_WRITER_FEATURE_MATRIX.MD")
        try:
            data = peare_lib.read_resource(entry, 0, size)
            assert hashlib.sha256(data).hexdigest() == PAYLOADS["EXT_WRITER_FEATURE_MATRIX.MD"]
            for offset in range(0, size, 7919):
                length = min(8197, size - offset)
                assert peare_lib.read_resource(entry, offset, length) == data[offset:offset + length]
        finally:
            peare_lib._lib.peare_resource_destroy(entry)


def test_apple_dos_nested_in_zip(peare_lib):
    opener = peare_lib.open_file(str(ROOT / "fixtures" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        image = "tests/formats/apple_dos/fixtures/dos33.do"
        assert rows[image]["is_container"]
        assert rows[image]["format"] == "APPLE_DOS"
        assert rows[image + "/BIG-RTIME.BIN"]["sha256"] == PAYLOADS["BIG-RTIME.BIN"]
        extended = "tests/formats/apple_dos/fixtures/dos33-80track.do"
        assert rows[extended]["format"] == "APPLE_DOS"
        assert rows[extended + "/EXT_WRITER_FEATURE_MATRIX.MD"]["sha256"] == PAYLOADS[
            "EXT_WRITER_FEATURE_MATRIX.MD"
        ]

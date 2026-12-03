"""Check standalone LZ4 frames through the public Opener ABI."""

import ctypes as C
import hashlib
import shutil
from pathlib import Path

import peare_opener as po


REPO = Path(__file__).resolve().parents[1]
FIXTURES = REPO / "tests" / "formats" / "lz4" / "fixtures"
CASES = [
    ("linked-checksummed.lz4", 123146,
     "548f3da3e7319579acf6727c1f1304d2a6b829943af5889cbe835717cc6615f0"),
    ("independent.lz4", 66787,
     "bf9d1ae46ae17cf77af3f5418ef502cd190a956dd444856a5e8a186742c72fa6"),
    ("block-size-1m.lz4", 66787,
     "bf9d1ae46ae17cf77af3f5418ef502cd190a956dd444856a5e8a186742c72fa6"),
    ("block-size-4m.lz4", 66787,
     "bf9d1ae46ae17cf77af3f5418ef502cd190a956dd444856a5e8a186742c72fa6"),
    ("uncompressed-block.lz4", 22168,
     "dbbc856ea9ad71b977c9a089d62898defd493a950502be888216d7fae16f7125"),
    ("concatenated.lz4", 10203,
     "591f0c00ba67343ec0870c0c5dfdbfe038d6d2942b8f4a1f400e2d4f622e55ec"),
    ("legacy.lz4", 5254,
     "6111db384a88d6e0513eba4bac8d74ba75f738aa5dd302dc41e3ecdc0bd90c59"),
]


def _read_payload(peare_lib, opener):
    assert opener.folder_count() == 1
    assert opener.resource_count(0) == 1
    resource = po._HANDLE()
    assert peare_lib._lib.peare_opener_open_resource_at(
        opener._h, 0, 0, C.byref(resource)
    ) == 0
    try:
        blob = po._Blob()
        assert peare_lib._lib.peare_resource_get_payload(resource, C.byref(blob)) == 0
        try:
            return blob.to_bytes()
        finally:
            peare_lib._lib.peare_blob_free(C.byref(blob))
    finally:
        peare_lib._lib.peare_resource_destroy(resource)


def _assert_case(peare_lib, path, expected_size, expected_hash):
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "LZ4"
        payload = _read_payload(peare_lib, opener)
    assert len(payload) == expected_size
    assert hashlib.sha256(payload).hexdigest() == expected_hash


def test_lz4_stream_variants_through_public_abi(peare_lib):
    for name, expected_size, expected_hash in CASES:
        _assert_case(peare_lib, FIXTURES / name, expected_size, expected_hash)


def test_lz4_detection_uses_content_not_extension(peare_lib, tmp_path):
    source = FIXTURES / "linked-checksummed.lz4"
    renamed = tmp_path / "payload.bin"
    shutil.copyfile(source, renamed)
    _assert_case(peare_lib, renamed, CASES[0][1], CASES[0][2])


def test_lz4_nested_in_zip_through_public_abi(peare_lib):
    outer = peare_lib.open_file(str(FIXTURES / "nested-lz4.zip"))
    assert outer is not None
    with outer:
        assert outer.container_format() == "ZIP"
        resource = po._HANDLE()
        assert peare_lib._lib.peare_opener_open_resource_at(
            outer._h, 0, 0, C.byref(resource)
        ) == 0
        try:
            source = po._HANDLE()
            assert peare_lib._lib.peare_resource_get_source(resource, C.byref(source)) == 0
        finally:
            peare_lib._lib.peare_resource_destroy(resource)
    nested = peare_lib._open_source(source)
    peare_lib._lib.peare_source_destroy(source)
    assert nested is not None
    with nested:
        assert nested.container_format() == "LZ4"
        payload = _read_payload(peare_lib, nested)
    assert len(payload) == CASES[0][1]
    assert hashlib.sha256(payload).hexdigest() == CASES[0][2]

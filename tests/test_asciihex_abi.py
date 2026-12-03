"""Check Adobe ASCIIHex decoding through the public Opener ABI."""

import ctypes as C
from pathlib import Path

import pytest

import peare_opener as po


ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "tests" / "formats" / "asciihex" / "fixtures" / "LZ4_STREAM.ahx"
SOURCE = ROOT / "docs" / "formats" / "LZ4_STREAM.md"


def read_payload(peare_lib, opener):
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


def test_asciihex_fixture_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURE))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ASCIIHEX"
        assert read_payload(peare_lib, opener) == SOURCE.read_bytes()


def test_asciihex_stream_nested_in_zip(peare_lib):
    outer = peare_lib.open_file(str(FIXTURE.parent / "nested-asciihex.zip"))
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
        assert nested.container_format() == "ASCIIHEX"
        assert read_payload(peare_lib, nested) == SOURCE.read_bytes()


@pytest.mark.parametrize("encoded,expected", [(b"4>", b"@"), (b">", b"")])
def test_asciihex_odd_nibble_and_empty_stream(peare_lib, tmp_path, encoded, expected):
    path = tmp_path / "sample.ahx"
    path.write_bytes(encoded)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ASCIIHEX"
        assert read_payload(peare_lib, opener) == expected


def test_asciihex_ignores_adobe_whitespace(peare_lib, tmp_path):
    path = tmp_path / "whitespace.ahx"
    path.write_bytes(b"4\t1\x00\x0c>")
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert read_payload(peare_lib, opener) == b"A"


@pytest.mark.parametrize("encoded", [b"4G>", b"41>junk", b"4141"])
def test_asciihex_rejects_bad_data_and_missing_marker(peare_lib, tmp_path, encoded):
    path = tmp_path / "invalid.asciihex"
    path.write_bytes(encoded)
    assert peare_lib.open_file(str(path)) is None


def test_asciihex_is_not_detected_from_ordinary_text(peare_lib, tmp_path):
    path = tmp_path / "notes.txt"
    path.write_bytes(FIXTURE.read_bytes())
    assert peare_lib.open_file(str(path)) is None


def test_asciihex_suffix_does_not_override_detected_zip(peare_lib, tmp_path):
    source = ROOT / "tests" / "formats" / "lz4" / "fixtures" / "nested-lz4.zip"
    path = tmp_path / "archive.ahx"
    path.write_bytes(source.read_bytes())
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ZIP"

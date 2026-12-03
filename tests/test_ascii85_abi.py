"""Check Adobe ASCII85 decoding through the public Opener ABI."""

import ctypes as C
from pathlib import Path

import pytest

import peare_opener as po


ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "tests" / "formats" / "ascii85" / "fixtures" / "LZ4_STREAM.a85"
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


def test_ascii85_adobe_fixture_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURE))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ASCII85"
        assert read_payload(peare_lib, opener) == SOURCE.read_bytes()


def test_ascii85_filter_stream_detected_by_suffix(peare_lib, tmp_path):
    encoded = FIXTURE.read_bytes().replace(b"<~", b"", 1)
    path = tmp_path / "payload.ascii85"
    path.write_bytes(encoded)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ASCII85"
        assert read_payload(peare_lib, opener) == SOURCE.read_bytes()


def test_ascii85_wrapped_content_detected_without_suffix(peare_lib, tmp_path):
    path = tmp_path / "payload.txt"
    path.write_bytes(FIXTURE.read_bytes())
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ASCII85"
        assert read_payload(peare_lib, opener) == SOURCE.read_bytes()


def test_ascii85_unwrapped_stream_nested_in_zip(peare_lib):
    outer = peare_lib.open_file(str(FIXTURE.parent / "nested-ascii85.zip"))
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
        assert nested.container_format() == "ASCII85"
        assert read_payload(peare_lib, nested) == SOURCE.read_bytes()


def test_ascii85_zero_shortcut_from_adobe_spec(peare_lib, tmp_path):
    path = tmp_path / "zero.a85"
    path.write_bytes(b"<~z~>")
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ASCII85"
        assert read_payload(peare_lib, opener) == b"\0" * 4


@pytest.mark.parametrize(
    "encoded,expected",
    [(b"<~!!~>", b"\0"), (b"<~!!!~>", b"\0\0"), (b"<~!!!!~>", b"\0\0\0")],
)
def test_ascii85_final_partial_tuple_lengths(peare_lib, tmp_path, encoded, expected):
    path = tmp_path / "partial.a85"
    path.write_bytes(encoded)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert read_payload(peare_lib, opener) == expected


@pytest.mark.parametrize(
    "encoded",
    [b"<~!~>", b"<~!z~>", b"<~uuuuu~>", b"<~!!!!!~>garbage", b"<~!!!!!"],
)
def test_ascii85_rejects_malformed_tuples_and_terminators(peare_lib, tmp_path, encoded):
    path = tmp_path / "invalid.a85"
    path.write_bytes(encoded)
    opener = peare_lib.open_file(str(path))
    assert opener is None

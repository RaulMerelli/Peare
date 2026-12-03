"""Check RFC 4648 Base64 decoding through the public Opener ABI."""

import ctypes as C
from pathlib import Path

import pytest

import peare_opener as po


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "formats" / "base64" / "fixtures"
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


def test_base64_fixture_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "LZ4_STREAM.base64"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BASE64"
        assert read_payload(peare_lib, opener) == SOURCE.read_bytes()


@pytest.mark.parametrize(
    "encoded,expected",
    [(b"", b""), (b"Zg==", b"f"), (b"Zm8=", b"fo"), (b"Zm9v", b"foo"),
     (b"+/8=", b"\xfb\xff"), (b"-_8", b"\xfb\xff")],
)
def test_base64_padding_and_alphabets(peare_lib, tmp_path, encoded, expected):
    path = tmp_path / "sample.base64url"
    path.write_bytes(encoded)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert read_payload(peare_lib, opener) == expected


@pytest.mark.parametrize(
    "encoded",
    [b"A", b"Zg=", b"Zg===", b"Zg==A", b"Z h==", b"+_8=", b"Zh==", b"Zm9v!"],
)
def test_base64_rejects_bad_quantums_and_characters(peare_lib, tmp_path, encoded):
    path = tmp_path / "invalid.base64"
    path.write_bytes(encoded)
    assert peare_lib.open_file(str(path)) is None


def test_base64_nested_in_zip_through_public_abi(peare_lib):
    outer = peare_lib.open_file(str(FIXTURES / "nested-base64.zip"))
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
        assert nested.container_format() == "BASE64"
        assert read_payload(peare_lib, nested) == SOURCE.read_bytes()


def test_base64_suffix_does_not_override_detected_zip(peare_lib, tmp_path):
    source = ROOT / "tests" / "formats" / "lz4" / "fixtures" / "nested-lz4.zip"
    path = tmp_path / "archive.base64"
    path.write_bytes(source.read_bytes())
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ZIP"


def test_base64_suffix_disambiguates_a_valid_mz_prefix(peare_lib, tmp_path):
    path = tmp_path / "payload.base64"
    path.write_bytes(b"MZA=")
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BASE64"
        assert read_payload(peare_lib, opener) == b"\x31\x90"

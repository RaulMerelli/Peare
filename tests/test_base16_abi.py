"""Check RFC 4648 Base16 decoding through the public Opener ABI."""

import ctypes as C
from pathlib import Path

import pytest

import peare_opener as po


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "formats" / "base16" / "fixtures"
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


def test_base16_fixture_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "LZ4_STREAM.base16"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BASE16"
        assert read_payload(peare_lib, opener) == SOURCE.read_bytes()


@pytest.mark.parametrize("encoded,expected", [(b"", b""), (b"41", b"A"), (b"aF00", b"\xaf\0")])
def test_base16_empty_and_case_insensitive_digits(peare_lib, tmp_path, encoded, expected):
    path = tmp_path / "sample.hexbytes"
    path.write_bytes(encoded)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert read_payload(peare_lib, opener) == expected


@pytest.mark.parametrize("encoded", [b"0", b"4>", b"41 42", b"41\n42", b"GG"])
def test_base16_rejects_odd_lengths_and_non_hex_characters(peare_lib, tmp_path, encoded):
    path = tmp_path / "invalid.base16"
    path.write_bytes(encoded)
    assert peare_lib.open_file(str(path)) is None


def test_base16_nested_in_zip_through_public_abi(peare_lib):
    outer = peare_lib.open_file(str(FIXTURES / "nested-base16.zip"))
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
        assert nested.container_format() == "BASE16"
        assert read_payload(peare_lib, nested) == SOURCE.read_bytes()


def test_base16_suffix_does_not_override_detected_zip(peare_lib, tmp_path):
    source = ROOT / "tests" / "formats" / "lz4" / "fixtures" / "nested-lz4.zip"
    path = tmp_path / "archive.base16"
    path.write_bytes(source.read_bytes())
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ZIP"

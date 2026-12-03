"""Check RFC 4648 Base32 decoding through the public Opener ABI."""

import ctypes as C
from pathlib import Path

import pytest

import peare_opener as po


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "formats" / "base32" / "fixtures"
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


@pytest.mark.parametrize("name", ["LZ4_STREAM.base32", "LZ4_STREAM.base32hex"])
def test_base32_standard_and_hex_fixtures(peare_lib, name):
    opener = peare_lib.open_file(str(FIXTURES / name))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BASE32"
        assert read_payload(peare_lib, opener) == SOURCE.read_bytes()


@pytest.mark.parametrize(
    "extension,encoded,expected",
    [("base32", b"MY======", b"f"), ("base32", b"MZXQ====", b"fo"),
     ("base32", b"MZXW6===", b"foo"), ("base32", b"MZXW6YQ=", b"foob"),
     ("base32", b"MZXW6YTB", b"fooba"), ("base32", b"MZXW6YTBOI======", b"foobar"),
     ("base32hex", b"CPNMUOJ1E8======", b"foobar")],
)
def test_base32_padding_and_alphabets(peare_lib, tmp_path, extension, encoded, expected):
    path = tmp_path / ("sample." + extension)
    path.write_bytes(encoded)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert read_payload(peare_lib, opener) == expected


@pytest.mark.parametrize(
    "encoded",
    [b"A", b"MY=====", b"MY======A", b"NB======", b"01======", b"MY ====", b"!!!!!!!!"],
)
def test_base32_rejects_bad_quantums_padding_and_characters(peare_lib, tmp_path, encoded):
    path = tmp_path / "invalid.base32"
    path.write_bytes(encoded)
    assert peare_lib.open_file(str(path)) is None


def test_base32_standard_and_hex_nested_in_zip(peare_lib):
    outer = peare_lib.open_file(str(FIXTURES / "nested-base32.zip"))
    assert outer is not None
    sources = []
    with outer:
        assert outer.container_format() == "ZIP"
        for index in range(2):
            resource = po._HANDLE()
            assert peare_lib._lib.peare_opener_open_resource_at(
                outer._h, 0, index, C.byref(resource)
            ) == 0
            try:
                source = po._HANDLE()
                assert peare_lib._lib.peare_resource_get_source(resource, C.byref(source)) == 0
                sources.append(source)
            finally:
                peare_lib._lib.peare_resource_destroy(resource)

    for source in sources:
        nested = peare_lib._open_source(source)
        peare_lib._lib.peare_source_destroy(source)
        assert nested is not None
        with nested:
            assert nested.container_format() == "BASE32"
            assert read_payload(peare_lib, nested) == SOURCE.read_bytes()


def test_base32_suffix_does_not_override_detected_zip(peare_lib, tmp_path):
    source = ROOT / "tests" / "formats" / "lz4" / "fixtures" / "nested-lz4.zip"
    path = tmp_path / "archive.base32"
    path.write_bytes(source.read_bytes())
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ZIP"

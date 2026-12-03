"""Check RFC 2045 Quoted-Printable decoding through the public Opener ABI."""

import ctypes as C
from pathlib import Path

import pytest

import peare_opener as po


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "formats" / "quoted_printable" / "fixtures"
SOURCE = ROOT / "docs" / "formats" / "LZ4_STREAM.md"


def source_payload():
    return SOURCE.read_bytes().replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")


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


def test_quoted_printable_fixture_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "LZ4_STREAM.qp"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "QUOTED_PRINTABLE"
        assert read_payload(peare_lib, opener) == source_payload()


@pytest.mark.parametrize(
    "encoded,expected",
    [
        (b"", b""),
        (b"plain text", b"plain text"),
        (b"A=42=2f", b"AB/"),
        (b"one\r\ntwo", b"one\r\ntwo"),
        (b"one=\r\ntwo", b"onetwo"),
        (b"=20x=09\r\n", b" x\t\r\n"),
    ],
)
def test_quoted_printable_decodes_literals_escapes_and_line_breaks(
    peare_lib, tmp_path, encoded, expected
):
    path = tmp_path / "sample.quoted-printable"
    path.write_bytes(encoded)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert read_payload(peare_lib, opener) == expected


def test_quoted_printable_soft_break_at_maximum_line_length(peare_lib, tmp_path):
    path = tmp_path / "wrapped.qp"
    path.write_bytes(b"A" * 75 + b"=\r\nB")
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert read_payload(peare_lib, opener) == b"A" * 75 + b"B"


@pytest.mark.parametrize(
    "encoded",
    [
        b"=",
        b"=0",
        b"=XZ",
        b"bare\nline",
        b"bare\rline",
        b"trailing \r\n",
        b"trailing\t",
        b"A" * 77,
        b"A" * 75 + b" =\r\n",
    ],
)
def test_quoted_printable_rejects_malformed_or_noncanonical_lines(
    peare_lib, tmp_path, encoded
):
    path = tmp_path / "invalid.qp"
    path.write_bytes(encoded)
    assert peare_lib.open_file(str(path)) is None


def test_quoted_printable_nested_in_zip_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "nested-quoted-printable.zip"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ZIP"
        resource = po._HANDLE()
        assert peare_lib._lib.peare_opener_open_resource_at(
            opener._h, 0, 0, C.byref(resource)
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
        assert nested.container_format() == "QUOTED_PRINTABLE"
        assert read_payload(peare_lib, nested) == source_payload()


def test_quoted_printable_suffix_does_not_override_detected_zip(peare_lib, tmp_path):
    source = ROOT / "tests" / "formats" / "base16" / "fixtures" / "nested-base16.zip"
    path = tmp_path / "archive.qp"
    path.write_bytes(source.read_bytes())
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ZIP"

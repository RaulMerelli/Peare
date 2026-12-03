"""Check standalone Brotli streams through the public Opener ABI."""

import hashlib
from pathlib import Path

import ctypes as C
import peare_opener as po


REPO = Path(__file__).resolve().parents[1]
FIXTURES = REPO / "tests" / "formats" / "brotli" / "fixtures"
EXPECTED_SIZE = 4949
EXPECTED_SHA256 = "cb26445c5ad58f77fbe608eb9cea38af725b8d5d1e79661553c8722e5f016d47"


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


def _assert_readme(payload):
    assert len(payload) == EXPECTED_SIZE
    assert hashlib.sha256(payload).hexdigest() == EXPECTED_SHA256


def test_brotli_file_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "README.md.br"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BROTLI"
        _assert_readme(_read_payload(peare_lib, opener))


def test_brotli_nested_in_zip_through_public_abi(peare_lib):
    outer = peare_lib.open_file(str(FIXTURES / "nested-brotli.zip"))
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
        assert nested.container_format() == "BROTLI"
        _assert_readme(_read_payload(peare_lib, nested))


def test_brotli_empty_payload_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "empty.br"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BROTLI"
        assert _read_payload(peare_lib, opener) == b""


def test_brotli_output_larger_than_decoder_chunk(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "ModuleFormat.cpp.br"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BROTLI"
        resource = _read_payload(peare_lib, opener)
    assert len(resource) == 122736
    assert hashlib.sha256(resource).hexdigest() == (
        "26147b1d5ee6c4bf5270975a1cbb781a84d87f4528dac781f3af9832103777eb"
    )

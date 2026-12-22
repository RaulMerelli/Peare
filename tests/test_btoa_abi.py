"""Verify classic btoa and xbtoa5 with independent libxad fixtures."""

import ctypes as C
from pathlib import Path
import shutil

import pytest

import peare_opener as po

FIXTURES = Path(__file__).resolve().parent / "formats" / "btoa" / "fixtures"
INPUTS = FIXTURES.parent / "inputs"


def read_payload(lib, opener):
    assert opener.resource_count(0) == 1
    resource = po._HANDLE()
    assert lib._lib.peare_opener_open_resource_at(opener._h, 0, 0, C.byref(resource)) == 0
    try:
        blob = po._Blob()
        assert lib._lib.peare_resource_get_payload(resource, C.byref(blob)) == 0
        try:
            return blob.to_bytes()
        finally:
            lib._lib.peare_blob_free(C.byref(blob))
    finally:
        lib._lib.peare_resource_destroy(resource)


@pytest.mark.parametrize("name", ["hello", "zeroes", "allbytes"])
@pytest.mark.parametrize("suffix", [".btoa", ".btoa5"])
def test_btoa_reference_payloads(peare_lib, name, suffix):
    opener = peare_lib.open_file(str(FIXTURES / (name + suffix)))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BTOA"
        assert read_payload(peare_lib, opener) == (INPUTS / name).read_bytes()


def test_btoa_detected_by_content(peare_lib, tmp_path):
    path = tmp_path / "encoded.dat"
    shutil.copyfile(FIXTURES / "hello.btoa5", path)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BTOA"
        assert read_payload(peare_lib, opener) == (INPUTS / "hello").read_bytes()

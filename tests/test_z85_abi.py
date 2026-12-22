"""Verify ZeroMQ Z85 decoding through the public Opener ABI."""

import ctypes as C
from pathlib import Path
import shutil

import peare_opener as po

ROOT = Path(__file__).resolve().parent / "formats" / "z85"


def test_z85_reference_payload(peare_lib):
    opener = peare_lib.open_file(str(ROOT / "fixtures" / "loremipsum.z85"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "Z85"
        assert opener.resource_count(0) == 1
        resource = po._HANDLE()
        assert peare_lib._lib.peare_opener_open_resource_at(
            opener._h, 0, 0, C.byref(resource)
        ) == 0
        try:
            blob = po._Blob()
            assert peare_lib._lib.peare_resource_get_payload(resource, C.byref(blob)) == 0
            try:
                assert blob.to_bytes() == (ROOT / "inputs" / "loremipsum.raw").read_bytes()
            finally:
                peare_lib._lib.peare_blob_free(C.byref(blob))
        finally:
            peare_lib._lib.peare_resource_destroy(resource)


def test_z85_is_not_detected_without_suffix(peare_lib, tmp_path):
    path = tmp_path / "unlabelled.txt"
    shutil.copyfile(ROOT / "fixtures" / "loremipsum.z85", path)
    opener = peare_lib.open_file(str(path))
    if opener is not None:
        with opener:
            assert opener.container_format() != "Z85"

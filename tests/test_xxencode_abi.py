"""Check XXencode samples through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import ctypes as C
import peare_opener as po
import pytest


REPO = Path(__file__).resolve().parents[1]
FIXTURE = REPO / "tests" / "formats" / "xxencode" / "fixtures" / "translated-table.xxe"
CLASSIC_FIXTURE = REPO / "tests" / "formats" / "xxencode" / "fixtures" / "classic.xxe"
EXPECTED_SIZE = 1155
EXPECTED_SHA256 = "a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294"


def _read_payload(peare_lib, opener, resource_index=0, expected_count=1):
    assert opener.folder_count() == 1
    assert opener.resource_count(0) == expected_count
    resource = po._HANDLE()
    assert peare_lib._lib.peare_opener_open_resource_at(
        opener._h, 0, resource_index, C.byref(resource)
    ) == 0
    try:
        context = po._Context()
        assert peare_lib._lib.peare_resource_get_context(
            resource, C.byref(context)
        ) == 0
        try:
            assert context.type_utf8.to_bytes() == b"XXE_FILE"
            assert context.identifier_utf8.to_bytes() == b"payload.txt"
        finally:
            peare_lib._lib.peare_resource_context_free(C.byref(context))
        blob = po._Blob()
        assert peare_lib._lib.peare_resource_get_payload(resource, C.byref(blob)) == 0
        try:
            return blob.to_bytes()
        finally:
            peare_lib._lib.peare_blob_free(C.byref(blob))
    finally:
        peare_lib._lib.peare_resource_destroy(resource)


def _assert_payload(payload):
    assert len(payload) == EXPECTED_SIZE
    assert hashlib.sha256(payload).hexdigest() == EXPECTED_SHA256


def test_xxencode_translation_table_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURE))
    assert opener is not None
    with opener:
        assert opener.container_format() == "XXE"
        _assert_payload(_read_payload(peare_lib, opener))


def test_xxencode_detection_uses_content_not_extension(peare_lib, tmp_path):
    renamed = tmp_path / "encoded.bin"
    shutil.copyfile(CLASSIC_FIXTURE, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "XXE"
        _assert_payload(_read_payload(peare_lib, opener))


@pytest.mark.parametrize("line_ending", [b"\r", b"\r\n"])
def test_xxencode_classic_tableless_and_line_endings(peare_lib, tmp_path, line_ending):
    classic = CLASSIC_FIXTURE.read_bytes()
    classic = classic.replace(b"\r\n", b"\n").replace(b"\r", b"\n")
    encoded = tmp_path / "classic.bin"
    encoded.write_bytes(classic.replace(b"\n", line_ending))

    opener = peare_lib.open_file(str(encoded))
    assert opener is not None
    with opener:
        assert opener.container_format() == "XXE"
        _assert_payload(_read_payload(peare_lib, opener))


def test_xxencode_concatenated_blocks(peare_lib, tmp_path):
    classic = CLASSIC_FIXTURE.read_bytes()
    encoded = tmp_path / "concatenated.xxe"
    encoded.write_bytes(b"mail preamble\n" + classic + b"\n" + classic + b"mail trailer\n")

    opener = peare_lib.open_file(str(encoded))
    assert opener is not None
    with opener:
        assert opener.container_format() == "XXE"
        _assert_payload(_read_payload(peare_lib, opener, 0, 2))
        _assert_payload(_read_payload(peare_lib, opener, 1, 2))

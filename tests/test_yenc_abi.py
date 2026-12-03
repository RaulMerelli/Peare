"""Check yEnc blocks through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import ctypes as C
import peare_opener as po
import pytest


ROOT = Path(__file__).resolve().parents[1]
FIXTURES = ROOT / "tests" / "formats" / "yenc" / "fixtures"
PAYLOAD_SIZE = 1155
PAYLOAD_SHA256 = "a4adce0451504433597c9a3ea3e0259f4ff0f978f084ce7fa17f89527f88e294"


def _read_payload(peare_lib, opener, index=0, expected_count=1):
    assert opener.folder_count() == 1
    assert opener.resource_count(0) == expected_count
    resource = po._HANDLE()
    assert peare_lib._lib.peare_opener_open_resource_at(
        opener._h, 0, index, C.byref(resource)
    ) == 0
    try:
        context = po._Context()
        assert peare_lib._lib.peare_resource_get_context(
            resource, C.byref(context)
        ) == 0
        try:
            assert context.type_utf8.to_bytes() == b"YENC_FILE"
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


def _assert_source(payload):
    assert len(payload) == PAYLOAD_SIZE
    assert hashlib.sha256(payload).hexdigest() == PAYLOAD_SHA256


def test_yenc_single_part_through_public_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "single.yenc"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "YENC"
        _assert_source(_read_payload(peare_lib, opener))


def test_yenc_detection_uses_content_not_extension(peare_lib, tmp_path):
    renamed = tmp_path / "article.bin"
    shutil.copyfile(FIXTURES / "single.yenc", renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "YENC"
        _assert_source(_read_payload(peare_lib, opener))


def test_yenc_multipart_reassembles_only_complete_file(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "multipart.yenc"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "YENC"
        _assert_source(_read_payload(peare_lib, opener))


def test_yenc_legacy_multipart_without_total(peare_lib, tmp_path):
    source = (FIXTURES / "multipart.yenc").read_bytes().replace(b" total=3", b"")
    path = tmp_path / "legacy.yenc"
    path.write_bytes(source)
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "YENC"
        _assert_source(_read_payload(peare_lib, opener))


def test_yenc_incomplete_multipart_exposes_unselectable_parts(peare_lib, tmp_path):
    source = (FIXTURES / "multipart.yenc").read_bytes()
    first_end = source.find(b"\r\n=yend ")
    assert first_end >= 0
    next_begin = source.find(b"=ybegin ", first_end + 2)
    assert next_begin >= 0
    incomplete = tmp_path / "incomplete.yenc"
    incomplete.write_bytes(source[:next_begin])

    opener = peare_lib.open_file(str(incomplete))
    assert opener is not None
    with opener:
        assert opener.container_format() == "YENC"
        partial = _read_payload(peare_lib, opener)
        assert len(partial) < PAYLOAD_SIZE


@pytest.mark.parametrize("field", [b"crc32", b"pcrc32"])
def test_yenc_rejects_bad_crc(peare_lib, tmp_path, field):
    fixture = "single.yenc" if field == b"crc32" else "multipart.yenc"
    source = (FIXTURES / fixture).read_bytes()
    marker = field + b"="
    index = source.find(marker)
    assert index >= 0
    digit = index + len(marker)
    corrupt = bytearray(source)
    corrupt[digit] = ord("0") if corrupt[digit] != ord("0") else ord("1")
    path = tmp_path / "bad-crc.yenc"
    path.write_bytes(corrupt)

    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.resource_count(0) == 0

"""Exercise BeFS through the public Opener ABI."""

import ctypes as C
import shutil
from contextlib import contextmanager
from pathlib import Path

import pytest

from test_callback_source_abi import _find_resource
from peare_opener import _HANDLE

ROOT = Path(__file__).resolve().parent / "formats" / "befs"
FIXTURES = ROOT / "fixtures"
SAMPLES = ("beos_r3.1.img", "beos_r4.5.img", "beos_r5.img")
EXPECTED_FILE = b'This file should be named "FILENAME".\n'


@contextmanager
def _open_child(peare_lib, parent, name):
    resource, _ = _find_resource(parent, name)
    source = _HANDLE()
    try:
        assert parent._L.peare_resource_get_source(resource, C.byref(source)) == 0
        child = peare_lib._open_source(source)
        assert child is not None
        with child:
            yield child
    finally:
        if source:
            peare_lib._lib.peare_source_destroy(source)
        peare_lib._lib.peare_resource_destroy(resource)


@pytest.mark.parametrize("sample", SAMPLES)
def test_befs_content_detection_tree_and_payload(peare_lib, sample):
    path = FIXTURES / sample
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BEFS"
        rows = {row["path"]: row for row in opener.normalized_tree(include_resource_type=True)}
        assert "home" in rows
        assert "home/Desktop" in rows
        assert "FILENAME/FILENAME" in rows
        assert rows["FILENAME/FILENAME"]["size"] == len(EXPECTED_FILE)
        with _open_child(peare_lib, opener, "FILENAME") as child:
            assert child.read_member_bytes("FILENAME") == EXPECTED_FILE


def test_befs_top_level_detection_ignores_filename(peare_lib, tmp_path):
    renamed = tmp_path / "volume.data"
    shutil.copyfile(FIXTURES / "beos_r5.img", renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "BEFS"
        with _open_child(peare_lib, opener, "FILENAME") as child:
            assert child.read_member_bytes("FILENAME") == EXPECTED_FILE


def test_befs_public_abi_supports_positioned_reads(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "beos_r5.img"))
    assert opener is not None
    with opener:
        with _open_child(peare_lib, opener, "FILENAME") as child:
            resource, size = _find_resource(child, "FILENAME")
            try:
                assert size == len(EXPECTED_FILE)
                assert peare_lib.read_resource(resource, 0, 7) == EXPECTED_FILE[:7]
                assert peare_lib.read_resource(resource, 7, 11) == EXPECTED_FILE[7:18]
                assert peare_lib.read_resource(resource, size - 5, 5) == EXPECTED_FILE[-5:]
            finally:
                peare_lib._lib.peare_resource_destroy(resource)


def test_befs_does_not_claim_system_v_bfs(peare_lib):
    other = Path(__file__).resolve().parent / "formats" / "sysv-bfs" / "fixtures" / "empty.img"
    opener = peare_lib.open_file(str(other))
    assert opener is not None
    with opener:
        assert opener.container_format() == "SYSV_BFS"

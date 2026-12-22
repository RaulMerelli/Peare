"""Exercise QNX 4 images through the public Opener ABI."""

import ctypes as C
import hashlib
import os
import shutil
from pathlib import Path

import pytest

from peare_opener import _HANDLE
from test_callback_source_abi import _find_resource

ROOT = Path(__file__).parent / "formats" / "qnx4"
SAMPLE = os.environ.get("PEARE_QNX4_SAMPLE")
FILES = {
    "file.txt": b"wow much qnx\n",
    "symlink.txt": b"directory/another.txt",
    "dir": b"directory",
    "very_long_file_name_that_will_never_fit_in_a_regular_directory_entry.txt": b"very long file indeed\n",
    "another_very_long_file_name_to_find_out_how_the_long_entries_work.txt": b"how long?\n",
}


@pytest.mark.parametrize("image", ("hard.img", "floppy.img"))
def test_qnx4_content_detection(peare_lib, tmp_path, image):
    renamed = tmp_path / "volume.dat"
    shutil.copyfile(ROOT / "fixtures" / image, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "QNX4"
        assert {row["path"] for row in opener.normalized_tree()} == {
            ".altboot", ".bitmap", ".boot", ".inodes"
        }


def test_qnx4_nested(peare_lib):
    opener = peare_lib.open_file(str(ROOT / "containers" / "hard.zip"))
    assert opener is not None
    with opener:
        resource, _ = _find_resource(opener, "hard.img")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(resource, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                assert child.container_format() == "QNX4"
                assert len(child.normalized_tree()) == 4
        finally:
            if source:
                peare_lib._lib.peare_source_destroy(source)
            peare_lib._lib.peare_resource_destroy(resource)


@pytest.mark.skipif(not SAMPLE, reason="Set PEARE_QNX4_SAMPLE for the external populated image")
def test_qnx4_populated(peare_lib):
    path = Path(SAMPLE)
    assert hashlib.sha256(path.read_bytes()).hexdigest() == (
        "213c260d08c9a98db3237a7b6a64a89d504780f282e3e754a64fb52075dab408"
    )
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "QNX4"
        rows = {row["path"]: row for row in opener.normalized_tree(include_resource_type=True)}
        assert set(rows) == set(FILES) | {
            ".altboot", ".bitmap", ".boot", ".inodes", ".longfilenames",
            "directory", "directory/another.txt"
        }
        for name, payload in FILES.items():
            assert opener.read_member_bytes(name) == payload
        for name in ("dir", "symlink.txt"):
            assert rows[name]["resource_type"] == "QNX4_SYMLINK"
        assert rows["directory/another.txt"]["sha256"] == hashlib.sha256(b"very realtime\n").hexdigest()
        directory, _ = _find_resource(opener, "directory")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(directory, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                assert child.read_member_bytes("another.txt") == b"very realtime\n"
        finally:
            if source:
                peare_lib._lib.peare_source_destroy(source)
            peare_lib._lib.peare_resource_destroy(directory)
        resource, size = _find_resource(opener, "file.txt")
        try:
            assert peare_lib.read_resource(resource, 4, size - 4) == FILES["file.txt"][4:]
        finally:
            peare_lib._lib.peare_resource_destroy(resource)

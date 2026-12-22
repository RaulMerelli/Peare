"""Exercise System V BFS through the public Opener ABI."""

import ctypes as C
import hashlib
import os
from pathlib import Path

import pytest

from peare_opener import _HANDLE
from test_callback_source_abi import _find_resource

FIXTURES = Path(__file__).resolve().parent / "formats" / "sysv-bfs"
SAMPLE = os.environ.get("PEARE_SYSV_BFS_SAMPLE")


def test_sysv_bfs_empty(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "fixtures" / "empty.img"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "SYSV_BFS"
        assert opener.normalized_tree() == []


def test_sysv_bfs_nested(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "containers" / "empty.zip"))
    assert opener is not None
    with opener:
        resource, _ = _find_resource(opener, "empty.img")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(resource, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                assert child.container_format() == "SYSV_BFS"
                assert child.normalized_tree() == []
        finally:
            if source:
                peare_lib._lib.peare_source_destroy(source)
            peare_lib._lib.peare_resource_destroy(resource)


@pytest.mark.skipif(not SAMPLE, reason="Set PEARE_SYSV_BFS_SAMPLE for the external oracle sample")
def test_sysv_bfs_populated(peare_lib):
    path = Path(SAMPLE)
    assert hashlib.sha256(path.read_bytes()).hexdigest() == (
        "e0ad1a2a780e80de2f755b20c435b41c4c6befba6724fb8d5dc3e13d3ea782c7"
    )
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    with opener:
        assert opener.container_format() == "SYSV_BFS"
        rows = opener.normalized_tree(recurse_containers=False)
        assert {row["path"] for row in rows} == {
            "a", *(f"a{i:04d}" for i in range(8)), "fssetter", "This is a big "
        }
        resource, size = _find_resource(opener, "fssetter")
        try:
            assert size == 39836
            for offset in (0, 511, 4095, size - 1):
                count = min(8192, size - offset)
                assert len(peare_lib.read_resource(resource, offset, count)) == count
            data = peare_lib.read_resource(resource, 0, size)
            assert hashlib.sha256(data).hexdigest() == (
                "506fb047672b75795d7fea9e2a454101069465b7488d91d2f1d62f9393310ed6"
            )
        finally:
            peare_lib._lib.peare_resource_destroy(resource)

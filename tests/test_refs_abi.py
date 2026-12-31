"""Exercise the sampled ReFS layout through the public Opener ABI."""

import ctypes as C
import hashlib
import os
from contextlib import ExitStack
from pathlib import Path

import pytest
import zstandard

from peare_opener import _Context, _HANDLE
from test_callback_source_abi import _find_resource

FIXTURE = Path(__file__).parent / "formats" / "refs" / "fixtures" / "win10-1803-refs3.4.raw.zst"
EXPECTED = {
    "coucou/arg.txt": (5, "626ac1e7e116882fc175f4b18c1b3a02aa7be096bfa2b987c5b3ae3e87718f23"),
    "coucou/bat.txt": (5, "32764abe98a8e4aa529450c4b1f7e2c87330500739df8e7f910e23105a558e9b"),
    "coucou/ciao/bye.txt": (11, "d832f0ab85700dc42752d9cc15add59bee1bcc6a912ef386a612e02db339a97c"),
    "coucou/fsutil.txt": (1060, "d4a180781b44e83a8bb41dcf3e7435580f0c640abb3d1e0a86c601f5e1eb4d9d"),
    "System Volume Information/IndexerVolumeGuid": (76, "8405e15e7fea6da5aae01121b3f4bef03c341819821ee25513431a97a69b0d3c"),
    "System Volume Information/WPSettings.dat": (12, "56db43eb7249843de48da030b177ec87d3e091f79da75951ffb51b998f4c5e5c"),
    "test/aaa.txt": (171, "37fc25daa5cb33ff53154b1acf146bb5f901062b1ca465dadbd04b9d6771939a"),
    "test/intest/bbb.txt": (239, "ab33db79663f6e81037190d8a9bc8446ba1166dc415914de4ddcc794c8805578"),
}


def _set_sparse(file):
    if os.name != "nt":
        return
    import msvcrt

    returned = C.c_ulong()
    handle = C.c_void_p(msvcrt.get_osfhandle(file.fileno()))
    ok = C.windll.kernel32.DeviceIoControl(
        handle, 0x900C4, None, 0, None, 0, C.byref(returned), None
    )
    assert ok, "Could not mark temporary ReFS fixture sparse"


@pytest.fixture(scope="module")
def disk_image(tmp_path_factory):
    output = tmp_path_factory.mktemp("refs") / "refs.raw"
    position = 0
    with FIXTURE.open("rb") as compressed, output.open("w+b") as disk:
        _set_sparse(disk)
        with zstandard.ZstdDecompressor().stream_reader(compressed) as reader:
            while True:
                block = reader.read(1024 * 1024)
                if not block:
                    break
                if block.count(b"\0") != len(block):
                    disk.seek(position)
                    disk.write(block)
                position += len(block)
        disk.truncate(position)
    try:
        yield output
    finally:
        output.unlink()


def _resource_children(lib, opener):
    for folder in range(opener.folder_count()):
        for index in range(opener.resource_count(folder)):
            resource = _HANDLE()
            assert opener._L.peare_opener_open_resource_at(opener._h, folder, index, C.byref(resource)) == 0
            context = _Context()
            assert opener._L.peare_resource_get_context(resource, C.byref(context)) == 0
            try:
                if context.is_container:
                    source = _HANDLE()
                    assert opener._L.peare_resource_get_source(resource, C.byref(source)) == 0
                    try:
                        child = lib._open_source(source)
                        if child is not None:
                            yield child
                    finally:
                        opener._L.peare_source_destroy(source)
            finally:
                opener._L.peare_resource_context_free(C.byref(context))
                opener._L.peare_resource_destroy(resource)


def _find_refs(lib, opener, stack, depth=0):
    if opener.container_format() == "REFS":
        return opener
    if depth >= 4:
        return None
    for child in _resource_children(lib, opener):
        stack.enter_context(child)
        found = _find_refs(lib, child, stack, depth + 1)
        if found is not None:
            return found
    return None


def _open_child(lib, parent, name):
    for folder in range(parent.folder_count()):
        for index in range(parent.resource_count(folder)):
            resource = _HANDLE()
            assert parent._L.peare_opener_open_resource_at(parent._h, folder, index, C.byref(resource)) == 0
            context = _Context()
            assert parent._L.peare_resource_get_context(resource, C.byref(context)) == 0
            try:
                match = context.identifier_utf8.to_bytes().decode("utf-8") == name
                if match:
                    source = _HANDLE()
                    assert parent._L.peare_resource_get_source(resource, C.byref(source)) == 0
                    try:
                        child = lib._open_source(source)
                        assert child is not None
                        return child
                    finally:
                        parent._L.peare_source_destroy(source)
            finally:
                parent._L.peare_resource_context_free(C.byref(context))
                parent._L.peare_resource_destroy(resource)
    raise AssertionError(f"Missing resource {name}")


def test_refs_content_detection_tree_and_payload_hashes(peare_lib, disk_image):
    with ExitStack() as stack:
        root = peare_lib.open_file(str(disk_image))
        assert root is not None
        stack.enter_context(root)
        refs = _find_refs(peare_lib, root, stack)
        assert refs is not None
        paths = {row["path"] for row in refs.normalized_tree()}
        assert set(EXPECTED).issubset(paths)
        for path, (size, digest) in EXPECTED.items():
            parts = path.split("/")
            parent = refs
            nested = []
            for directory in parts[:-1]:
                parent = _open_child(peare_lib, parent, directory)
                nested.append(parent)
            try:
                payload = parent.read_member_bytes(parts[-1])
                assert len(payload) == size
                assert hashlib.sha256(payload).hexdigest() == digest
            finally:
                for child in reversed(nested):
                    child.close()


def test_refs_reads_payload_by_public_positioned_abi(peare_lib, disk_image):
    with ExitStack() as stack:
        root = peare_lib.open_file(str(disk_image))
        assert root is not None
        stack.enter_context(root)
        refs = _find_refs(peare_lib, root, stack)
        assert refs is not None
        coucou = _open_child(peare_lib, refs, "coucou")
        stack.enter_context(coucou)
        resource, size = _find_resource(coucou, "arg.txt")
        try:
            assert size == 5
            payload = peare_lib.read_resource(resource, 0, size)
            assert hashlib.sha256(payload).hexdigest() == EXPECTED["coucou/arg.txt"][1]
        finally:
            coucou._L.peare_resource_destroy(resource)

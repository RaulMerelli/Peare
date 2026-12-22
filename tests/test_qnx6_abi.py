"""Exercise QNX 6 images through the public Opener ABI."""

import ctypes as C
import hashlib
import os
import tarfile
from pathlib import Path

import pytest

from peare_opener import _HANDLE
from test_callback_source_abi import _find_resource

IMAGE = os.environ.get("PEARE_QNX6_SAMPLE")
ORACLE = os.environ.get("PEARE_QNX6_TAR")
ENDIAN_IMAGES = (
    ("PEARE_QNX6_LE_SAMPLE", "78a8cd6f729d2b1b57e30fb1eb50933ad6cbba72943cbded837a03617b9dd364"),
    ("PEARE_QNX6_BE_SAMPLE", "033f124a4f1fe279286d585a9304be565686df86651348dde738fad93f39b34c"),
)


@pytest.mark.skipif(not IMAGE or not ORACLE, reason="Set PEARE_QNX6_SAMPLE and PEARE_QNX6_TAR")
def test_qnx6_against_independent_tar(peare_lib):
    assert hashlib.sha256(Path(IMAGE).read_bytes()).hexdigest() == (
        "7dc3b4f771d9c74af6df0643124c18450357cdb9b01c892d48613b11dc3a3554"
    )
    assert hashlib.sha256(Path(ORACLE).read_bytes()).hexdigest() == (
        "c0e9a2c9cc2eda05ff02589e75179ae590773da3b2477f67ee28cd7b1983b0a0"
    )
    opener = peare_lib.open_file(IMAGE)
    assert opener is not None
    with opener, tarfile.open(ORACLE) as archive:
        assert opener.container_format() == "QNX6"
        rows = {r["path"]: r for r in opener.normalized_tree(
            recurse_empty_containers_only=True, include_resource_type=True)}
        members = {m.name.rstrip("/"): m for m in archive.getmembers()}
        # The formatter creates .boot; the upstream tar command uses a shell glob.
        assert set(rows) == set(members) | {".boot"}
        for name, member in members.items():
            row = rows[name]
            if member.isdir():
                assert row["resource_type"] == "QNX6_DIR"
            elif member.issym():
                assert row["resource_type"] == "QNX6_SYMLINK"
                assert row["sha256"] == hashlib.sha256(member.linkname.encode()).hexdigest()
            elif member.isfifo():
                assert row["resource_type"] == "QNX6_FIFO"
            else:
                assert member.isfile()
                payload = archive.extractfile(member).read()
                assert row["size"] == len(payload)
                assert row["sha256"] == (hashlib.sha256(payload).hexdigest() if payload else "")
        resource, size = _find_resource(opener, "this_file_is_large")
        try:
            expected = archive.extractfile(members["this_file_is_large"]).read()
            assert peare_lib.read_resource(resource, 1001, size - 1001) == expected[1001:]
        finally:
            peare_lib._lib.peare_resource_destroy(resource)
        directory, _ = _find_resource(opener, "directory_1")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(directory, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                assert child.container_format() == "QNX6"
                assert child.read_member_bytes("link_message.txt") == b"directory_1_1/message.txt"
        finally:
            if source:
                peare_lib._lib.peare_source_destroy(source)
            peare_lib._lib.peare_resource_destroy(directory)


@pytest.mark.parametrize("variable,digest", ENDIAN_IMAGES)
def test_qnx6_byte_order(peare_lib, variable, digest):
    path = os.environ.get(variable)
    if not path:
        pytest.skip(f"Set {variable} for the external populated image")
    assert hashlib.sha256(Path(path).read_bytes()).hexdigest() == digest
    opener = peare_lib.open_file(path)
    assert opener is not None
    with opener:
        assert opener.container_format() == "QNX6"
        rows = {r["path"]: r for r in opener.normalized_tree(
            recurse_empty_containers_only=True, include_resource_type=True)}
        assert set(rows) == {
            ".boot", "another_very_long_file_name_to_find_out_how_the_long_entries_work.txt",
            "dir", "directory", "directory/another.txt", "file.txt", "symlink.txt",
            "very_long_file_name_that_will_never_fit_in_a_regular_directory_entry.txt",
        }
        assert rows["dir"]["resource_type"] == "QNX6_SYMLINK"
        assert rows["symlink.txt"]["resource_type"] == "QNX6_SYMLINK"
        assert opener.read_member_bytes("file.txt") == b"wow much qnx\n"
        assert rows["directory/another.txt"]["sha256"] == hashlib.sha256(b"very realtime\n").hexdigest()

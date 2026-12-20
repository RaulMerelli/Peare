"""Verify independent ROMFS images through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path
import ctypes as C

import pytest

ROOT = Path(__file__).parent / "formats" / "romfs"
PAYLOAD = b"Peare ROMFS fixture payload.\nSecond line verifies exact, lazy reads.\n"


def test_romfs_payloads_and_renamed_detection(peare_lib, tmp_path):
    renamed = tmp_path / "volume.dat"
    shutil.copyfile(ROOT / "fixtures" / "basic.img", renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ROMFS"
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["README.txt"]["sha256"] == hashlib.sha256(
            b"ROMFS reader fixture input.\nThis file is source payload, not a filesystem image.\n"
        ).hexdigest()
        assert rows["nested/payload.bin"]["sha256"] == hashlib.sha256(PAYLOAD).hexdigest()
        assert rows["nested/empty.txt"]["size"] == 0


def test_romfs_lazy_positioned_reads(peare_lib):
    from test_callback_source_abi import _find_resource
    from peare_opener import _HANDLE

    opener = peare_lib.open_file(str(ROOT / "fixtures" / "basic.img"))
    assert opener is not None
    with opener:
        directory, _ = _find_resource(opener, "nested")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(directory, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                resource, size = _find_resource(child, "payload.bin")
                try:
                    assert size == len(PAYLOAD)
                    assert peare_lib.read_resource(resource, 0, size) == PAYLOAD
                    assert peare_lib.read_resource(resource, 18, 19) == PAYLOAD[18:37]
                finally:
                    peare_lib._lib.peare_resource_destroy(resource)
        finally:
            if source:
                peare_lib._lib.peare_source_destroy(source)
            peare_lib._lib.peare_resource_destroy(directory)


@pytest.mark.parametrize("container", ("nested.tar", "nested.zip"))
def test_romfs_nested_inside_archives(peare_lib, container):
    opener = peare_lib.open_file(str(ROOT / "containers" / container))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["basic.img"]["format"] == "ROMFS"
        assert rows["basic.img/nested/payload.bin"]["sha256"] == hashlib.sha256(PAYLOAD).hexdigest()

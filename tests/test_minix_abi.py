"""Verify independent MINIX images through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import pytest

ROOT = Path(__file__).parent / "formats" / "minix"
HASHES = {
    "readme.txt": "cb26445c5ad58f77fbe608eb9cea38af725b8d5d1e79661553c8722e5f016d47",
    "nested/guide.md": "b2c56e91f59828dd052773f3c08027d9b0ba91126eb14eac80e49dccbd78a41d",
    "nested/large.py": "6622ee29696d48a9410e261ac8065a84d6d4cc99fd7000920d6014b4b8867662",
    "link": hashlib.sha256(b"nested/guide.md").hexdigest(),
}


@pytest.mark.parametrize("image", ("v1-14.img", "v1-30.img", "v2-14.img", "v2-30.img",
                                   "v3-1024.img", "v3-4096.img"))
def test_minix_payloads(peare_lib, tmp_path, image):
    renamed = tmp_path / "volume.dat"
    shutil.copyfile(ROOT / "fixtures" / image, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "MINIX"
        rows = {r["path"]: r for r in opener.normalized_tree(recurse_empty_containers_only=True)}
        for path in ("readme.txt", "nested/guide.md", "link"):
            assert rows[path]["sha256"] == HASHES[path]
        if image in ("v1-14.img", "v2-30.img", "v3-1024.img"):
            assert rows["nested/large.py"]["sha256"] == HASHES["nested/large.py"]


@pytest.mark.parametrize("image", ("v1-14.img", "v2-30.img", "v3-1024.img"))
def test_minix_positioned_reads(peare_lib, image):
    from test_callback_source_abi import _find_resource
    from peare_opener import _HANDLE
    import ctypes as C

    opener = peare_lib.open_file(str(ROOT / "fixtures" / image))
    assert opener is not None
    with opener:
        directory, _ = _find_resource(opener, "nested")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(directory, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                resource, size = _find_resource(child, "large.py")
                try:
                    data = peare_lib.read_resource(resource, 0, size)
                    assert hashlib.sha256(data).hexdigest() == HASHES["nested/large.py"]
                    for offset in range(0, size, 7919):
                        length = min(8197, size - offset)
                        assert peare_lib.read_resource(resource, offset, length) == data[offset:offset + length]
                finally:
                    peare_lib._lib.peare_resource_destroy(resource)
        finally:
            if source:
                peare_lib._lib.peare_source_destroy(source)
            peare_lib._lib.peare_resource_destroy(directory)


@pytest.mark.parametrize("container", ("nested.tar", "nested.zip"))
def test_minix_nested(peare_lib, container):
    opener = peare_lib.open_file(str(ROOT / "containers" / container))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["v1-14.img"]["format"] == "MINIX"
        assert rows["v1-14.img/nested/guide.md"]["sha256"] == HASHES["nested/guide.md"]


def test_minix_shifted_zones(peare_lib):
    opener = peare_lib.open_file(str(ROOT / "fixtures" / "v3-shift.img"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree(recurse_containers=False)}
        assert rows["readme.txt"]["sha256"] == HASHES["nested/guide.md"]
        assert rows["indirect.cpp"]["sha256"] == (
            "8b54601a34c2e0de50be923f4b05e7dacaa378e2ee6234ffab2222b3784125aa"
        )


def test_minix_util_linux_empty(peare_lib):
    opener = peare_lib.open_file(str(ROOT / "fixtures" / "util-v1.img"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "MINIX"
        assert opener.normalized_tree() == []

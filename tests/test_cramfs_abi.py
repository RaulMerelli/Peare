"""Verify independently generated CramFS variants through the public ABI."""

import hashlib
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent
FIXTURES = ROOT / "formats" / "cramfs" / "fixtures"
PAYLOADS = {
    "arm32.elf": ROOT / "formats" / "elf-firmware" / "fixtures" / "arm32.elf",
    "nested/aarch64.elf": ROOT / "formats" / "elf-firmware" / "fixtures" / "aarch64.elf",
    "nested/payload.txt": ROOT / "formats" / "isz" / "inputs" / "fixture-payload.txt",
}


@pytest.mark.parametrize("image", [
    "standard-padded-le.img",
    "extended-le.img",
    "extended-be.img",
    "xip-padded-le.img",
    "xip-padded-be.img",
    "shifted-root-le.img",
    "direct-le.img",
    "direct-padded-be.img",
])
def test_cramfs_variants_match_independent_inputs(peare_lib, image):
    expected = {name: path.read_bytes() for name, path in PAYLOADS.items()}
    expected["nested/zeros.bin"] = bytes(12289)
    opener = peare_lib.open_file(str(FIXTURES / image))
    assert opener is not None
    with opener:
        assert opener.container_format() == "CRAMFS"
        rows = opener.normalized_tree(recurse_empty_containers_only=True)
        actual = {
            row["path"].replace("\\", "/").lstrip("/"): (row["size"], row["sha256"])
            for row in rows if not (row["is_container"] and row["size"] == 0)
        }
        assert actual == {
            name: (len(data), hashlib.sha256(data).hexdigest())
            for name, data in expected.items()
        }


@pytest.mark.parametrize("image", ["xip-padded-le.img", "xip-padded-be.img"])
def test_cramfs_positioned_reads(peare_lib, image):
    import ctypes as C

    from peare_opener import _HANDLE
    from test_callback_source_abi import _find_resource

    opener = peare_lib.open_file(str(FIXTURES / image))
    assert opener is not None
    with opener:
        directory, _ = _find_resource(opener, "nested")
        source = _HANDLE()
        try:
            assert opener._L.peare_resource_get_source(directory, C.byref(source)) == 0
            child = peare_lib._open_source(source)
            assert child is not None
            with child:
                resource, size = _find_resource(child, "zeros.bin")
                try:
                    assert size == 12289
                    for offset in (0, 4095, 8191, 12288):
                        length = min(4099, size - offset)
                        assert peare_lib.read_resource(resource, offset, length) == bytes(length)
                finally:
                    peare_lib._lib.peare_resource_destroy(resource)
        finally:
            if source:
                peare_lib._lib.peare_source_destroy(source)
            peare_lib._lib.peare_resource_destroy(directory)


def test_cramfs_empty_padded_root(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "empty-padded-le.img"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "CRAMFS"
        assert opener.normalized_tree() == []

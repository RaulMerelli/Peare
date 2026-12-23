"""Read independent Apple sparsebundle fixtures through the public Opener ABI."""

import ctypes as C
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess

import pytest

from peare_opener import _Blob, _HANDLE
from test_callback_source_abi import _find_resource
from test_gui_archive_test import _qt_environment

ROOT = Path(__file__).resolve().parent
FIXTURES = ROOT / "formats" / "sparsebundle" / "fixtures"
CASES = {
    "amiga": (ROOT / "formats/amiga_rdb/fixtures/large-block.hdf", "Partition 1 \u2014 Amiga DH0", 131072),
    "minix": (ROOT / "formats/minix/fixtures/v2-30.img", "Whole disk", 0),
    "ufs2": (ROOT / "fixtures/ufs2/ufs2.raw", "Partition 1 \u2014 BSD disklabel partition", 8192),
}


@pytest.mark.parametrize("name", CASES)
def test_sparsebundle_logical_disk_reads(peare_lib, name):
    reference, resource_name, start = CASES[name]
    expected = reference.read_bytes()
    opener = peare_lib.open_file(str(FIXTURES / (name + ".sparsebundle")))
    assert opener is not None
    with opener:
        assert opener.container_format() == "SPARSEBUNDLE"
        resource, size = _find_resource(opener, resource_name)
        try:
            data = expected[start:start + size]
            assert len(data) == size
            for offset in range(0, size, 65537):
                length = min(65537, size - offset)
                assert peare_lib.read_resource(resource, offset, length) == data[offset:offset + length]
            offsets = [0, 511, 1048576 - start - 17, 1048576 - start,
                       1048576 - start + 7, size - 13]
            with ThreadPoolExecutor(max_workers=4) as pool:
                chunks = list(pool.map(lambda p: peare_lib.read_resource(resource, p, 4099), offsets))
            assert chunks == [data[p:p + 4099] for p in offsets]
            assert peare_lib.read_resource(resource, size, 1) == b""
        finally:
            opener._L.peare_resource_destroy(resource)


@pytest.mark.parametrize("name,child_format,leaf", [
    ("amiga", "AMIGA_VOLUME", "HELLO.TXT"),
    ("minix", "MINIX", "nested/large.py"),
    ("ufs2", "UFS", "a_directory/a_file"),
])
def test_sparsebundle_nested_filesystem(peare_lib, name, child_format, leaf):
    reference, resource_name, _ = CASES[name]
    original = peare_lib.open_file(str(reference))
    bundle = peare_lib.open_file(str(FIXTURES / (name + ".sparsebundle")))
    assert original is not None and bundle is not None
    with original, bundle:
        reference_rows = original.normalized_tree(max_depth=3)
        rows = {r["path"]: r for r in bundle.normalized_tree(max_depth=3)}
        assert rows[resource_name]["format"] == child_format
        expected = [r for r in reference_rows if r["path"].endswith(leaf)]
        actual = [r for p, r in rows.items() if p.endswith("/" + leaf)]
        assert len(expected) == len(actual) == 1
        assert actual[0]["size"] == expected[0]["size"]
        assert actual[0]["sha256"] == expected[0]["sha256"]


def test_sparsebundle_probe_and_source(peare_lib):
    lib = peare_lib._lib
    lib.peare_opener_probe_directory.argtypes = [C.c_char_p, C.POINTER(C.c_int)]
    lib.peare_opener_probe_directory.restype = C.c_int
    result = C.c_int(-1)
    assert lib.peare_opener_probe_directory(str(FIXTURES).encode(), C.byref(result)) == 0
    assert result.value == 0
    assert lib.peare_opener_probe_directory(str(FIXTURES / "minix.sparsebundle").encode(), C.byref(result)) == 0
    assert result.value != 0
    assert lib.peare_opener_probe_directory(None, C.byref(result)) != 0


def test_sparsebundle_sources_are_protected(peare_lib):
    bundle = FIXTURES / "ufs2.sparsebundle"
    opener = peare_lib.open_file(str(bundle))
    assert opener is not None
    with opener:
        lib = peare_lib._lib
        count = C.c_size_t()
        assert lib.peare_opener_get_source_file_count(opener._h, C.byref(count)) == 0
        lib.peare_opener_get_source_file_path.argtypes = [_HANDLE, C.c_size_t, C.POINTER(_Blob)]
        lib.peare_opener_get_source_file_path.restype = C.c_int
        paths = set()
        for index in range(count.value):
            path = _Blob()
            assert lib.peare_opener_get_source_file_path(opener._h, index, C.byref(path)) == 0
            try:
                paths.add(Path(path.to_bytes().decode("utf-8")).resolve())
            finally:
                lib.peare_blob_free(C.byref(path))
        assert {p.resolve() for p in bundle.rglob("*") if p.is_file()} <= paths


@pytest.mark.parametrize("name", CASES)
def test_sparsebundle_gui_offscreen(peare_gui_path, name):
    result = subprocess.run([str(peare_gui_path), "--gui-test-archive", str(FIXTURES / (name + ".sparsebundle"))],
                            capture_output=True, text=True, timeout=90, check=False,
                            env=_qt_environment(ROOT.parent, peare_gui_path))
    assert result.returncode == 0, result.stdout + result.stderr
    assert "GUI archive test passed:" in result.stdout


def test_sparsebundle_gui_folder_activation(peare_gui_path, tmp_path):
    result = subprocess.run([str(peare_gui_path), "--folder-open-test", str(FIXTURES),
                             "minix.sparsebundle", str(tmp_path / "bundle.png")],
                            capture_output=True, text=True, timeout=90, check=False,
                            env=_qt_environment(ROOT.parent, peare_gui_path))
    assert result.returncode == 0, result.stdout + result.stderr
    assert (tmp_path / "bundle.png").is_file()

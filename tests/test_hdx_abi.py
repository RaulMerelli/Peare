"""Read independent 86Box HDX fixtures through the public Opener ABI."""

from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import shutil
import subprocess

import pytest

from test_callback_source_abi import _find_resource
from test_gui_archive_test import _qt_environment

ROOT = Path(__file__).resolve().parent
FIXTURES = ROOT / "formats/hdx/fixtures"
CASES = {
    "minix": (ROOT / "formats/minix/fixtures/v2-30.img", "Whole disk", 0, "MINIX", "nested/large.py"),
    "ufs2": (ROOT / "fixtures/ufs2/ufs2.raw", "Partition 1 \u2014 BSD disklabel partition", 8192,
             "UFS", "a_directory/a_file"),
}


@pytest.mark.parametrize("name", CASES)
def test_hdx_disk_and_nested_filesystem(peare_lib, tmp_path, name):
    reference, resource_name, start, child_format, leaf = CASES[name]
    renamed = tmp_path / "disk.dat"
    shutil.copyfile(FIXTURES / (name + ".hdx"), renamed)
    original = peare_lib.open_file(str(reference))
    opener = peare_lib.open_file(str(renamed))
    assert original is not None and opener is not None
    with original, opener:
        assert opener.container_format() == "HDX"
        resource, size = _find_resource(opener, resource_name)
        try:
            data = reference.read_bytes()[start:start + size]
            assert len(data) == size
            offsets = list(range(0, size, 65537))
            with ThreadPoolExecutor(max_workers=4) as pool:
                chunks = list(pool.map(lambda p: peare_lib.read_resource(resource, p, 65537), offsets))
            assert chunks == [data[p:p + 65537] for p in offsets]
            assert peare_lib.read_resource(resource, size, 1) == b""
        finally:
            opener._L.peare_resource_destroy(resource)
        expected = [r for r in original.normalized_tree() if r["path"].endswith(leaf)]
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows[resource_name]["format"] == child_format
        actual = [r for p, r in rows.items() if p.endswith("/" + leaf)]
        assert len(expected) == len(actual) == 1
        assert (actual[0]["size"], actual[0]["sha256"]) == (expected[0]["size"], expected[0]["sha256"])


def test_hdx_blank(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "blank.hdx"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "HDX"
        resource, size = _find_resource(opener, "Whole disk")
        try:
            assert size == 4 * 4 * 17 * 512
            assert peare_lib.read_resource(resource, size - 7, 32) == bytes(7)
        finally:
            opener._L.peare_resource_destroy(resource)


def test_hdx_in_zip(peare_lib):
    opener = peare_lib.open_file(str(ROOT / "formats/hdx/containers/nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["minix.hdx"]["format"] == "HDX"
        assert rows["minix.hdx/Whole disk"]["format"] == "MINIX"
        assert any(p.endswith("nested/large.py") for p in rows)


@pytest.mark.parametrize("name", ("blank", "minix", "ufs2"))
def test_hdx_gui_offscreen(peare_gui_path, name):
    result = subprocess.run([str(peare_gui_path), "--gui-test-archive", str(FIXTURES / (name + ".hdx"))],
                            capture_output=True, text=True, timeout=90, check=False,
                            env=_qt_environment(ROOT.parent, peare_gui_path))
    assert result.returncode == 0, result.stdout + result.stderr
    assert "GUI archive test passed:" in result.stdout

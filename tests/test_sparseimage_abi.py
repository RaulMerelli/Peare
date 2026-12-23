"""Read independent Apple sparseimage fixtures through the public Opener ABI."""

import ctypes as C
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import shutil
import subprocess
import zipfile

import pytest

from test_callback_source_abi import READ, RELEASE, _find_resource
from test_gui_archive_test import _qt_environment
from test_tibx_abi import _open_source_with_password
from peare_opener import _HANDLE

ROOT = Path(__file__).resolve().parent
FIXTURES = ROOT / "formats/sparseimage/fixtures"
CASES = {
    "amiga": (ROOT / "formats/amiga_rdb/fixtures/large-block.hdf", "Partition 1 \u2014 Amiga DH0", 131072,
              "AMIGA_VOLUME", "HELLO.TXT"),
    "minix": (ROOT / "formats/minix/fixtures/v2-30.img", "Whole disk", 0, "MINIX", "nested/large.py"),
    "ufs2": (ROOT / "fixtures/ufs2/ufs2.raw", "Partition 1 \u2014 BSD disklabel partition", 8192,
             "UFS", "a_directory/a_file"),
}


@pytest.mark.parametrize("name", CASES)
def test_sparseimage_disk_and_nested_filesystem(peare_lib, name, tmp_path):
    reference, resource_name, start, child_format, leaf = CASES[name]
    image = FIXTURES / (name + ".sparseimage")
    renamed = tmp_path / "not-an-image.dat"
    shutil.copyfile(image, renamed)
    expected = reference.read_bytes()
    original = peare_lib.open_file(str(reference))
    opener = peare_lib.open_file(str(renamed))
    assert original is not None and opener is not None
    with original, opener:
        assert opener.container_format() == "SPARSEIMAGE"
        resource, size = _find_resource(opener, resource_name)
        try:
            data = expected[start:start + size]
            assert len(data) == size
            for offset in range(0, size, 65537):
                count = min(65537, size - offset)
                assert peare_lib.read_resource(resource, offset, count) == data[offset:offset + count]
            offsets = [0, 511, size - 13]
            if size > 1048576 - start + 4099:
                offsets.extend([1048576 - start - 17, 1048576 - start + 7])
            with ThreadPoolExecutor(max_workers=4) as pool:
                chunks = list(pool.map(lambda p: peare_lib.read_resource(resource, p, 4099), offsets))
            assert chunks == [data[p:p + 4099] for p in offsets]
            assert peare_lib.read_resource(resource, size, 1) == b""
        finally:
            opener._L.peare_resource_destroy(resource)
        reference_rows = original.normalized_tree(max_depth=3)
        rows = {r["path"]: r for r in opener.normalized_tree(max_depth=3)}
        assert rows[resource_name]["format"] == child_format
        expected_leaf = [r for r in reference_rows if r["path"].endswith(leaf)]
        actual = [r for p, r in rows.items() if p.endswith("/" + leaf)]
        assert len(expected_leaf) == len(actual) == 1
        assert (actual[0]["size"], actual[0]["sha256"]) == (expected_leaf[0]["size"], expected_leaf[0]["sha256"])


def test_sparseimage_extended_table_callback(peare_lib):
    # Cache nonzero pages of the decompressed fixture without expanding it on disk.
    page_size = 4096
    pages = {}
    zero = bytes(page_size)
    with zipfile.ZipFile(FIXTURES / "extension.zip") as archive:
        info = archive.getinfo("extension.sparseimage")
        size = info.file_size
        position = 0
        with archive.open(info) as stream:
            while True:
                block = stream.read(1024 * 1024)
                if not block:
                    break
                for start in range(0, len(block), page_size):
                    page = block[start:start + page_size]
                    if page != zero:
                        pages[position + start] = page
                position += len(block)
    assert position == size
    released = []

    @READ
    def read(context, offset, buffer, capacity, out_read):
        n = min(capacity, size - offset)
        data = bytearray(n)
        done = 0
        while done < n:
            at = offset + done
            base, within = divmod(at, page_size)
            page = pages.get(base * page_size, zero)
            count = min(n - done, page_size - within)
            data[done:done + count] = page[within:within + count]
            done += count
        C.memmove(buffer, bytes(data), n)
        out_read[0] = n
        return 0

    @RELEASE
    def release(context):
        released.append(True)

    lib = peare_lib._lib
    source = _HANDLE()
    assert lib.peare_source_create_callback(size, b"extended.sparseimage", None, read, release, C.byref(source)) == 0
    try:
        status, opener = _open_source_with_password(peare_lib, source, None)
        assert status == 0 and opener is not None
        with opener:
            assert opener.container_format() == "SPARSEIMAGE"
            resource, length = _find_resource(opener, "Whole disk")
            try:
                assert length == 1009 * 1048576
                payload = (ROOT / "formats/minix/fixtures/v2-30.img").read_bytes()[1024:1536]
                for band in (0, 1, 1007, 1008):
                    at = band * 1048576
                    assert peare_lib.read_resource(resource, at, 512) == payload
                    assert peare_lib.read_resource(resource, at + 512, 512) == bytes(512)
            finally:
                lib.peare_resource_destroy(resource)
    finally:
        lib.peare_source_destroy(source)
    assert released == [True]


@pytest.mark.parametrize("name", CASES)
def test_sparseimage_gui_offscreen(peare_gui_path, name):
    result = subprocess.run([str(peare_gui_path), "--gui-test-archive", str(FIXTURES / (name + ".sparseimage"))],
                            capture_output=True, text=True, timeout=90, check=False,
                            env=_qt_environment(ROOT.parent, peare_gui_path))
    assert result.returncode == 0, result.stdout + result.stderr
    assert "GUI archive test passed:" in result.stdout

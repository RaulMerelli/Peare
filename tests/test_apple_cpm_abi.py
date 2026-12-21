"""Check Apple II CP/M volumes through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import pytest

ROOT = Path(__file__).parent / "formats"
FIXTURES = ROOT / "apple_cpm" / "fixtures"
HELLO = ROOT / "dc42" / "payloads" / "HELLO.TXT"
BIG = Path(__file__).resolve().parents[1] / "src" / "opener" / "fs" / "F2fsReader.cpp"
SMALL = ROOT / "xz" / "inputs" / "arm.bin"


@pytest.mark.parametrize("image", ("sectors.do", "small.po", "blocks.po"))
def test_apple_cpm_files(peare_lib, tmp_path, image):
    renamed = tmp_path / ("volume.po" if image == "small.po" else "volume-without-extension")
    shutil.copyfile(FIXTURES / image, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "CPM"
        rows = {r["path"]: r for r in opener.normalized_tree()}
        if image == "blocks.po":
            expected = {f"FILE{i:02}.TXT": HELLO for i in range(23)}
            expected.update({"LARGE.BIN": BIG, "BIG.TEX": SMALL})
        else:
            expected = {"HELLO.TXT": HELLO}
            if image == "sectors.do":
                expected["LARGE.BIN"] = BIG
        assert set(rows) == set(expected)
        for name, source in expected.items():
            data = source.read_bytes()
            assert rows[name]["size"] == len(data)
            assert rows[name]["sha256"] == hashlib.sha256(data).hexdigest()
            assert opener.read_member_bytes(name) == data


def test_apple_cpm_ambiguous_order(peare_lib, tmp_path):
    renamed = tmp_path / "ambiguous"
    shutil.copyfile(FIXTURES / "small.po", renamed)
    assert peare_lib.open_file(str(renamed)) is None


def test_apple_cpm_nested(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES.parent / "containers" / "nested.zip"))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["blocks.po"]["format"] == "CPM"
        assert rows["blocks.po/LARGE.BIN"]["sha256"] == hashlib.sha256(BIG.read_bytes()).hexdigest()


def test_apple_cpm_positioned_reads(peare_lib):
    from test_callback_source_abi import _find_resource

    expected = BIG.read_bytes()
    for image in ("sectors.do", "blocks.po"):
        opener = peare_lib.open_file(str(FIXTURES / image))
        assert opener is not None
        with opener:
            entry, size = _find_resource(opener, "LARGE.BIN")
            try:
                assert size == len(expected)
                for offset in range(0, size, 1009):
                    length = min(2049, size - offset)
                    assert peare_lib.read_resource(entry, offset, length) == expected[offset:offset + length]
            finally:
                opener._L.peare_resource_destroy(entry)

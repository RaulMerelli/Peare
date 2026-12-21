"""Check Apple Pascal volumes through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import pytest

ROOT = Path(__file__).parent / "formats"
FIXTURES = ROOT / "apple_pascal" / "fixtures"
HELLO = ROOT / "dc42" / "payloads" / "HELLO.TXT"
BIG = ROOT / "xz" / "inputs" / "arm.bin"


@pytest.mark.parametrize("image", ("blocks.po", "sectors.do", "directory.po"))
def test_apple_pascal_files(peare_lib, tmp_path, image):
    renamed = tmp_path / "volume-without-extension"
    shutil.copyfile(FIXTURES / image, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "PASCAL"
        rows = {r["path"]: r for r in opener.normalized_tree()}
        if image == "directory.po":
            expected = {f"FILE{i:02}.TXT": HELLO for i in range(23)}
        elif image == "blocks.po":
            expected = {"HELLO.TXT": HELLO}
        else:
            expected = {"HELLO.TXT": HELLO}
        if image != "blocks.po":
            expected["BIG.TEXT"] = BIG
        assert set(rows) == set(expected)
        for name, source in expected.items():
            data = source.read_bytes()
            assert rows[name]["size"] == len(data)
            assert rows[name]["sha256"] == hashlib.sha256(data).hexdigest()
            assert opener.read_member_bytes(name) == data


def test_apple_pascal_nested(peare_lib):
    image = FIXTURES.parent / "containers" / "nested.zip"
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    with opener:
        rows = {r["path"]: r for r in opener.normalized_tree()}
        assert rows["blocks.po"]["format"] == "PASCAL"
        assert rows["blocks.po/HELLO.TXT"]["sha256"] == hashlib.sha256(HELLO.read_bytes()).hexdigest()


def test_apple_pascal_positioned_reads(peare_lib):
    from test_callback_source_abi import _find_resource

    expected = BIG.read_bytes()
    for image in ("sectors.do", "directory.po"):
        opener = peare_lib.open_file(str(FIXTURES / image))
        assert opener is not None
        with opener:
            entry, size = _find_resource(opener, "BIG.TEXT")
            try:
                assert size == len(expected)
                for offset in range(0, size, 127):
                    length = min(519, size - offset)
                    assert peare_lib.read_resource(entry, offset, length) == expected[offset:offset + length]
            finally:
                opener._L.peare_resource_destroy(entry)

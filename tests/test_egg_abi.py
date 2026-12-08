"""EGG extraction checks through the public Opener C ABI."""

import zlib
from pathlib import Path

import pytest

FORMATS = Path(__file__).resolve().parent / "formats"
FIXTURES = FORMATS / "egg" / "fixtures"
SOURCE = [
    ("hello.txt", 131, 0x1B239EB9),
    ("repeated.txt", 720, 0x33AB076A),
    ("binary.bin", 1024, 0xB70B4C26),
    ("empty.txt", 0, 0x00000000),
    ("euckr_content.txt", 71, 0x3E3E0F3F),
    ("large.txt", 131364, 0xFE5598EC),
    ("subdir/inner.txt", 28, 0xDA872F18),
    ("subdir/nested/deep.txt", 20, 0xAAB59C3D),
    ("뷁테스트.txt", 72, 0x64205EB3),
    ("한글파일.txt", 56, 0xF223D6EC),
]
SMALL = [
    ("empty.txt", 0, 0),
    ("precompressed.gz", 95, 0x6A94D1BC),
    ("prog.sys", 2060, 0xB54CCAB2),
    ("random.bin", 4096, 0x1BB92DFC),
    ("text.txt", 3150, 0x7A553A9D),
]
TWO_FILES = [("a.txt", 3150, 0x7A553A9D), ("b.bin", 512, 0x7735137B)]


def _case(filename, password, expected):
    return pytest.param(filename, password, expected, id=filename)


CASES = [
    _case("azo.egg", None, [("azo_fix.sys", 1602, 0x4A2AB0D2)]),
    _case("azo_pe.egg", None, [("hello.sys", 148781, 0xB9A7AA7C)]),
    _case("bzip2_big.egg", None, [("huge.txt", 8100000, 0xF4710E9F)]),
    _case("deflate5.egg", None, SMALL),
    _case("empty_noblock.egg", None, [("empty.txt", 0, 0)]),
    _case("enc_aes128.egg", "test1234", TWO_FILES),
    _case("enc_aes256.egg", "test1234", TWO_FILES),
    _case("enc_aes256_bzip2.egg", "test1234", [("text.txt", 9000, 0x1859C604)]),
    _case("enc_lea_bzip2.egg", "test1234", [("text.txt", 3600, 0x2C19AEC0)]),
    _case("enc_zip20.egg", "test1234", TWO_FILES),
    _case("enc_zip20_bzip2.egg", "test1234", [("text.txt", 9000, 0x1859C604)]),
    _case("lea128.egg", "test1234", SOURCE),
    _case("lea256.egg", "test1234", SOURCE),
    _case("lzma5.egg", None, SMALL),
    _case("mixed_store_deflate5.egg", None, SMALL),
    _case("posix.egg", None, [
        ("hello.txt", 25, 0x6C7B95E7),
        ("notes.txt", 54, 0x96E10D03),
        ("mydir/inner.txt", 19, 0xB3010A13),
    ]),
    _case("solid.egg", None, [
        ("a", 1, 0xE8B7BE43),
        ("empty.txt", 0, 0),
        ("hello.txt", 45, 0xEB50CC6A),
        ("lorem.txt", 2200, 0xCC0C6D8D),
        ("random.bin", 4096, 0xB4C1D904),
    ]),
    _case("split.vol1.egg", None, [("large_10M.txt", 10485774, 0xDEE4D582)]),
    _case("split_store.vol1.egg", None, [
        ("part0.bin", 40000, 0xCEE0AFEE),
        ("part1.bin", 40000, 0x00BD73AD),
        ("part2.bin", 40000, 0x18B848E0),
        ("part3.bin", 40000, 0xD0333732),
    ]),
    _case("store.egg", None, SOURCE),
    _case("store5.egg", None, SMALL),
    _case("zip20.egg", "test1234", SOURCE),
]


@pytest.mark.parametrize("filename,password,expected", CASES)
def test_egg_members_match_independent_crc_manifest(peare_lib, filename, password, expected):
    opener = peare_lib.open_file(str(FIXTURES / filename), password=password)
    assert opener is not None, f"could not open {filename}"
    try:
        assert opener.container_format() == "EGG"
        rows = opener.normalized_tree(recurse_containers=False)
        paths = {row["path"] for row in rows}
        assert paths == {name for name, _, _ in expected}
        for name, size, crc in expected:
            data = opener.read_member_bytes(name.split("/")[-1], max_size=32 * 1024 * 1024)
            assert len(data) == size, f"{filename}: {name} length"
            assert zlib.crc32(data) & 0xFFFFFFFF == crc, f"{filename}: {name} CRC"
    finally:
        opener.close()


def test_egg_detection_uses_content_not_suffix(peare_lib, tmp_path):
    image = tmp_path / "archive-without-extension"
    image.write_bytes((FIXTURES / "store.egg").read_bytes())
    opener = peare_lib.open_file(str(image))
    assert opener is not None
    try:
        assert opener.container_format() == "EGG"
        assert opener.read_member_bytes("hello.txt")
    finally:
        opener.close()


def test_egg_rejects_wrong_password_on_payload_read(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "enc_aes128.egg"), password="wrong")
    assert opener is not None
    try:
        with pytest.raises(RuntimeError, match="integrity"):
            opener.read_member_bytes("a.txt")
    finally:
        opener.close()

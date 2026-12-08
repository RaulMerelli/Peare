"""ISZ image extraction checks through the public Opener C ABI."""

import hashlib
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent / "formats" / "isz"
FIXTURES = ROOT / "fixtures"
INPUTS = ROOT / "inputs"

CASES = [
    ("ultraiso-zlib.isz", "fixture-payload.txt", "fixture-payload.txt"),
    ("ultraiso-zlib-multichunk.isz", "random.bin", "random.bin"),
    ("ultraiso-bzip2-zero-chunks.isz", "zero.bin", "zero.bin"),
    ("ultraiso-stored-chunks.isz", "RAW-LARG.BIN", "raw-large.bin"),
    ("ultraiso-udf.isz", "fixture-payload.txt", "fixture-payload.txt"),
]


@pytest.mark.parametrize("fixture,member,source", CASES)
def test_isz_payload_matches_source_through_abi(peare_lib, fixture, member, source):
    opener = peare_lib.open_file(str(FIXTURES / fixture))
    assert opener is not None, f"could not open {fixture}"
    try:
        assert opener.container_format() == "ISZ"
        rows = opener.normalized_tree(recurse_containers=False)
        assert [row["path"] for row in rows] == [member]
        expected = (INPUTS / source).read_bytes()
        actual = opener.read_member_bytes(member, max_size=4 * 1024 * 1024)
        assert len(actual) == len(expected)
        assert hashlib.sha256(actual).digest() == hashlib.sha256(expected).digest()
    finally:
        opener.close()


def test_isz_detection_uses_content_not_suffix(peare_lib, tmp_path):
    path = tmp_path / "disc-image-without-extension"
    path.write_bytes((FIXTURES / "ultraiso-zlib.isz").read_bytes())
    opener = peare_lib.open_file(str(path))
    assert opener is not None
    try:
        assert opener.container_format() == "ISZ"
        assert opener.read_member_bytes("fixture-payload.txt") == (
            INPUTS / "fixture-payload.txt"
        ).read_bytes()
    finally:
        opener.close()


@pytest.mark.parametrize("fixture", [
    "ultraiso-aes128.isz",
    "ultraiso-aes192.isz",
    "ultraiso-aes256.isz",
])
def test_isz_aes_payload_matches_source_through_abi(peare_lib, fixture):
    opener = peare_lib.open_file(str(FIXTURES / fixture), "test1234")
    assert opener is not None, f"could not open {fixture} with the correct password"
    try:
        assert opener.container_format() == "ISZ"
        actual = opener.read_member_bytes("RAW-LARG.BIN", max_size=4 * 1024 * 1024)
        expected = (INPUTS / "raw-large.bin").read_bytes()
        assert len(actual) == len(expected)
        assert hashlib.sha256(actual).digest() == hashlib.sha256(expected).digest()
    finally:
        opener.close()


@pytest.mark.parametrize("password", [None, "wrong-password"])
def test_isz_aes_rejects_missing_or_incorrect_password(peare_lib, password):
    opener = peare_lib.open_file(str(FIXTURES / "ultraiso-aes128.isz"), password)
    assert opener is None


def test_isz_split_payload_matches_source_through_abi(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "ultraiso-split.isz"))
    assert opener is not None, "could not open complete ISZ split set"
    try:
        assert opener.container_format() == "ISZ"
        actual = opener.read_member_bytes("RAW-LARG.BIN", max_size=4 * 1024 * 1024)
        expected = (INPUTS / "raw-large.bin").read_bytes()
        assert len(actual) == len(expected)
        assert hashlib.sha256(actual).digest() == hashlib.sha256(expected).digest()
    finally:
        opener.close()


def test_isz_split_set_supports_numbered_part_names(peare_lib, tmp_path):
    fixture_parts = [
        ("ultraiso-split.isz", "split.part01.isz"),
        ("ultraiso-split.i01", "split.part02.isz"),
        ("ultraiso-split.i02", "split.part03.isz"),
        ("ultraiso-split.i03", "split.part04.isz"),
    ]
    for source, target in fixture_parts:
        (tmp_path / target).write_bytes((FIXTURES / source).read_bytes())
    opener = peare_lib.open_file(str(tmp_path / "split.part01.isz"))
    assert opener is not None, "could not open numbered ISZ split set"
    try:
        actual = opener.read_member_bytes("RAW-LARG.BIN", max_size=4 * 1024 * 1024)
        expected = (INPUTS / "raw-large.bin").read_bytes()
        assert hashlib.sha256(actual).digest() == hashlib.sha256(expected).digest()
    finally:
        opener.close()


def test_isz_split_set_rejects_missing_segment(peare_lib, tmp_path):
    for source, target in [
        ("ultraiso-split.isz", "split.isz"),
        ("ultraiso-split.i01", "split.i01"),
        ("ultraiso-split.i03", "split.i03"),
    ]:
        (tmp_path / target).write_bytes((FIXTURES / source).read_bytes())
    assert peare_lib.open_file(str(tmp_path / "split.isz")) is None

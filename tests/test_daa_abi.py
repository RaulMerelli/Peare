"""Exercise DAA 1.0 images through the public Opener ABI."""

import hashlib
import shutil
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]
FIXTURES = REPO / "tests" / "formats" / "daa" / "fixtures"
PAYLOADS = REPO / "tests" / "formats" / "isz" / "inputs"


def _read_file(opener, name):
    rows = opener.snapshot()["tree"]
    row = next(item for item in rows if Path(item["path"]).name == name)
    return opener.read_member_bytes(row["path"])


def test_daa_plain_image_and_content_detection(peare_lib, tmp_path):
    sample = FIXTURES / "tiny-plain.daa"
    renamed = tmp_path / "disk-image.bin"
    shutil.copyfile(sample, renamed)

    with peare_lib.open_file(str(renamed)) as opener:
        assert opener.container_format() == "DAA"
        assert _read_file(opener, "fixture-payload.txt") == (
            PAYLOADS / "fixture-payload.txt"
        ).read_bytes()


def test_daa_password_protection_and_payload(peare_lib):
    sample = FIXTURES / "encrypted.daa"
    assert peare_lib.open_file(str(sample)) is None
    assert peare_lib.open_file(str(sample), password="wrong") is None
    with peare_lib.open_file(str(sample), password="test1234") as opener:
        payload = _read_file(opener, "random.bin")
        expected = (PAYLOADS / "random.bin").read_bytes()
        assert payload == expected
        assert hashlib.sha256(payload).digest() == hashlib.sha256(expected).digest()


def test_daa_split_set_reassembles_payload_and_rejects_missing_volume(
    peare_lib, tmp_path
):
    first = FIXTURES / "split-three.part01.daa"
    expected = (PAYLOADS / "random.bin").read_bytes() * 3
    with peare_lib.open_file(str(first)) as opener:
        payload = _read_file(opener, "random-2.4m.bin")
    assert payload == expected

    incomplete = tmp_path / "incomplete"
    incomplete.mkdir()
    shutil.copyfile(first, incomplete / first.name)
    shutil.copyfile(FIXTURES / "split-three.part03.daa",
                    incomplete / "split-three.part03.daa")
    assert peare_lib.open_file(str(incomplete / first.name)) is None

    numbered = tmp_path / "numbered"
    numbered.mkdir()
    for index in range(1, 4):
        shutil.copyfile(
            FIXTURES / f"split-three.part{index:02}.daa",
            numbered / f"split-three.{index:03}.daa",
        )
    with peare_lib.open_file(str(numbered / "split-three.001.daa")) as opener:
        assert _read_file(opener, "random-2.4m.bin") == expected


@pytest.mark.parametrize("name", [
    "split-three.part02.daa",
    "split-three.part03.daa",
])
def test_daa_continuation_volumes_are_not_standalone(peare_lib, name):
    assert peare_lib.open_file(str(FIXTURES / name)) is None

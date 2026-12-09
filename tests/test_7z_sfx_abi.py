"""Exercise 7-Zip SFX opening through the public Opener ABI."""

import shutil
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]
FIXTURES = REPO / "tests" / "formats" / "7z" / "fixtures"
PAYLOAD = REPO / "tests" / "formats" / "isz" / "inputs" / "fixture-payload.txt"


@pytest.mark.parametrize(("fixture_name", "member_name"), [
    ("7z-sfx.sfx", "fixture-payload.txt"),
    ("7z-sfx-gui.sfx", "fixture-payload.txt"),
    ("7z-sfx-config.sfx", "fixture-payload.txt"),
    ("7z-sfx-installer.sfx", "fixture-payload.txt"),
])
def test_7z_sfx_is_detected_by_content_and_extracts_payload(
    peare_lib, tmp_path, fixture_name, member_name
):
    renamed = tmp_path / "installer.bin"
    shutil.copyfile(FIXTURES / fixture_name, renamed)

    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "SEVEN_ZIP"
        assert opener.read_member_bytes(member_name) == PAYLOAD.read_bytes()


def test_7z_sfx_opens_when_nested_in_zip(peare_lib, tmp_path):
    import zipfile

    nested_archive = tmp_path / "parent.zip"
    with zipfile.ZipFile(nested_archive, "w", zipfile.ZIP_DEFLATED) as parent:
        parent.write(FIXTURES / "7z-sfx-installer.sfx", "setup.bin")

    with peare_lib.open_file(str(nested_archive)) as opener:
        tree = opener.normalized_tree(recurse_containers=True)
        row = next(item for item in tree if item["path"].endswith("fixture-payload.txt"))
        assert row["sha256"] == "282e9b08768370ac16888f11974660e3471d26d4a2ff5c858434194d7a3fe6bd"

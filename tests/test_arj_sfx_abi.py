"""Exercise ARJ self-extracting archives through the public Opener ABI."""

import shutil
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
FIXTURE = REPO / "tests" / "formats" / "arj" / "fixtures" / "arj-sfx.exe"
NESTED_FIXTURE = REPO / "tests" / "formats" / "arj" / "fixtures" / "arj-sfx-parent.zip"
PAYLOAD = REPO / "tests" / "formats" / "isz" / "inputs" / "fixture-payload.txt"


def test_arj_sfx_detected_by_content_and_extracts_payload(peare_lib, tmp_path):
    renamed = tmp_path / "installer.bin"
    shutil.copyfile(FIXTURE, renamed)

    with peare_lib.open_file(str(renamed)) as opener:
        assert opener.container_format() == "ARJ"
        assert opener.read_member_bytes("fixture-payload.txt") == PAYLOAD.read_bytes()


def test_arj_sfx_opens_when_nested_in_zip(peare_lib):
    with peare_lib.open_file(str(NESTED_FIXTURE)) as opener:
        tree = opener.normalized_tree(recurse_containers=True)
        row = next(item for item in tree if item["path"].endswith("fixture-payload.txt"))
        assert row["sha256"] == "282e9b08768370ac16888f11974660e3471d26d4a2ff5c858434194d7a3fe6bd"


def test_regular_pe_is_not_misdetected_as_arj_sfx(peare_lib):
    executable = REPO / "tests" / "formats" / "pe" / "fixtures" / "MerelliBattleShip.exe"
    with peare_lib.open_file(str(executable)) as opener:
        assert opener.container_format() == "PE"

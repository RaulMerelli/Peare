import hashlib
import os
from pathlib import Path

import pytest

SAMPLE = Path(os.environ.get("PEARE_TIA_PROJECT_SAMPLE", ""))
V21_SAMPLE = (
    Path(__file__).parent
    / "formats/tia/fixtures/v21/Vyber_nejmene_dvou_ze_tri.ap21"
)


def _assert_project_browse(peare_lib, sample, required_paths):
    root = sample.parent
    expected = {
        path.relative_to(root).as_posix(): (
            path.stat().st_size,
            hashlib.sha256(path.read_bytes()).hexdigest()
            if 0 < path.stat().st_size <= 64 * 1024 * 1024 else "",
        )
        for path in root.rglob("*")
        if path.is_file() and not path.is_symlink()
    }
    with peare_lib.open_file(str(sample)) as opener:
        assert opener.container_format() == "TIA_PROJECT"
        root_entries = [path for path in root.iterdir() if not path.is_symlink()]
        assert opener.resource_count(0) == len(root_entries)
        actual = {
            row["path"]: (row["size"], row["sha256"])
            for row in opener.normalized_tree(include_resource_type=True)
            if row["resource_type"] == "TIA_PROJECT_FILE"
        }
        assert actual == expected
        for path in required_paths:
            assert path in actual


def test_tia_v21_project_folder_is_browsed_through_public_abi(peare_lib):
    _assert_project_browse(
        peare_lib,
        V21_SAMPLE,
        ["Vyber_nejmene_dvou_ze_tri.ap21", "System/PEData.plf"],
    )


def test_tia_v17_project_folder_is_browsed_through_public_abi(peare_lib):
    if not SAMPLE.is_file():
        pytest.skip("Set PEARE_TIA_PROJECT_SAMPLE to a local TIA .ap17 descriptor")

    _assert_project_browse(
        peare_lib,
        SAMPLE,
        ["FactoryIO_Template_S7-1500_V15_V17.ap17", "IM/HMI/BrokerInfo.dat"],
    )


def test_tia_project_detection_rejects_mismatched_version_and_non_project_xml(
    peare_lib, tmp_path
):
    root = tmp_path / "project"
    root.mkdir()
    (root / "System").mkdir()
    invalid = root / "invalid.ap17"
    invalid.write_text(
        '<?xml version="1.0"?><Data Type="Project" Name="Test" '
        'ProjectCompatibilityVersion="16.0.0.0"/>',
        encoding="utf-8",
    )
    assert peare_lib.open_file(str(invalid)) is None
    assert peare_lib.last_open_status != 0

    other = root / "other.ap17"
    other.write_text('<?xml version="1.0"?><Data Type="Other"/>', encoding="utf-8")
    assert peare_lib.open_file(str(other)) is None
    assert peare_lib.last_open_status != 0

    minor_mismatch = root / "v21_1.ap21_1"
    minor_mismatch.write_bytes(V21_SAMPLE.read_bytes())
    assert peare_lib.open_file(str(minor_mismatch)) is None
    assert peare_lib.last_open_status != 0

import os
from pathlib import Path
import shutil

import pytest


SAMPLE = Path(os.environ.get("PEARE_WINCC_PROJECT_SAMPLE", ""))
ARCHIVE = Path(os.environ.get("PEARE_WINCC_PROJECT_ARCHIVE", ""))
PAYLOAD = Path(os.environ.get("PEARE_WINCC_PROJECT_PAYLOAD", ""))


def test_wincc_mcp_project_directory_is_browsed_through_public_abi(peare_lib, tmp_path):
    if not SAMPLE.is_file():
        pytest.skip("Set PEARE_WINCC_PROJECT_SAMPLE to an authentic WinCC .MCP file")

    root = tmp_path / "project"
    root.mkdir()
    descriptor = root / SAMPLE.name
    shutil.copyfile(SAMPLE, descriptor)
    if PAYLOAD.is_file():
        nested = root / "GraCS" / "Electronics" / "Content"
        nested.mkdir(parents=True)
        shutil.copyfile(PAYLOAD, nested / PAYLOAD.name)

    with peare_lib.open_file(str(descriptor)) as opener:
        assert opener.container_format() == "WINCC_PROJECT"
        rows = opener.normalized_tree(include_resource_type=True)
        if PAYLOAD.is_file():
            assert any(row["path"] == "GraCS" and
                       row["resource_type"] == "WINCC_PROJECT_DIRECTORY" for row in rows)
            assert any(row["path"] == f"GraCS/Electronics/Content/{PAYLOAD.name}" and
                       row["resource_type"] == "WINCC_PROJECT_FILE" for row in rows)
        assert any(row["path"] == descriptor.name and row["is_container"] for row in rows)


def test_wincc_mcp_is_detected_inside_an_archive_through_public_abi(peare_lib):
    if not ARCHIVE.is_file():
        pytest.skip("Set PEARE_WINCC_PROJECT_ARCHIVE to an official WinCC sample archive")

    with peare_lib.open_file(str(ARCHIVE)) as opener:
        assert opener.container_format() in {"ZIP", "SEVEN_ZIP"}
        rows = opener.normalized_tree(include_resource_type=True)
        mcp = [row for row in rows if row["path"].lower().endswith(".mcp")]
        assert mcp
        assert any(row["format"] == "WINCC_PROJECT" for row in mcp)
        assert any("WINCC_MCP_STREAM" in row.get("resource_type", "") for row in rows)


def test_wincc_mcp_detection_rejects_non_ole_and_truncated_files(peare_lib, tmp_path):
    non_ole = tmp_path / "not-a-project.mcp"
    non_ole.write_bytes(b"not a WinCC project")
    assert peare_lib.open_file(str(non_ole)) is None
    assert peare_lib.last_open_status != 0

    truncated = tmp_path / "truncated.mcp"
    truncated.write_bytes(bytes.fromhex("D0CF11E0A1B11AE1"))
    assert peare_lib.open_file(str(truncated)) is None
    assert peare_lib.last_open_status != 0

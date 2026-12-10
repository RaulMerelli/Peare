"""Exercise UEFI firmware volume parsing through the public Opener C ABI."""

import ctypes as C
import os
from pathlib import Path

import pytest

from peare_opener import _Context, _HANDLE


ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "tests" / "formats" / "uefi-fv" / "fixtures" / "OVMF_CODE.fd"


def test_ovmf_firmware_volume_enumerates_ffs_and_sections(peare_lib):
    original = FIXTURE.read_bytes()
    opener = peare_lib.open_file(str(FIXTURE))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        assert opener.container_format() == "UEFI_FIRMWARE_VOLUME"
        rows = opener.normalized_tree(include_resource_type=True)
        types = {row["resource_type"] for row in rows}
        assert "UEFI_FV_HEADER" in types
        assert "UEFI_FFS_FILE" in types
        assert "UEFI_FV_SECTION" in types

        header = opener.read_member_bytes("Firmware volume header")
        assert header[40:44] == b"_FVH"
        assert int.from_bytes(header[32:40], "little") <= len(original)

        files = [row for row in rows if row["resource_type"] == "UEFI_FFS_FILE"]
        sections = [row for row in rows if row["resource_type"] == "UEFI_FV_SECTION"]
        assert files
        assert sections
        for resource in (files[0], sections[0]):
            data = opener.read_member_bytes(resource["path"].rsplit("/", 1)[-1])
            assert len(data) == resource["size"]
            assert data


def test_lumia_uefi_firmware_volume_nested_in_elf(peare_lib):
    sample_path = os.environ.get("PEARE_LUMIA_UEFI_VHDX_SAMPLE")
    if not sample_path:
        pytest.skip("Set PEARE_LUMIA_UEFI_VHDX_SAMPLE to the local Lumia VHDX sample")

    opener = peare_lib.open_file(sample_path)
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        assert opener.container_format() == "VHDX"
        nested_rows = []
        found_partition = False
        for folder in range(opener.folder_count()):
            for index in range(opener.resource_count(folder)):
                resource = _HANDLE()
                assert opener._L.peare_opener_open_resource_at(
                    opener._h, folder, index, C.byref(resource)
                ) == 0
                source = _HANDLE()
                try:
                    context = _Context()
                    assert opener._L.peare_resource_get_context(
                        resource, C.byref(context)
                    ) == 0
                    name = context.identifier_utf8.to_bytes().decode("utf-8", "replace")
                    opener._L.peare_resource_context_free(C.byref(context))
                    if not name.startswith("Partition 19"):
                        continue
                    found_partition = True
                    assert opener._L.peare_resource_get_source(
                        resource, C.byref(source)
                    ) == 0
                    child = peare_lib._open_source(source)
                    assert child is not None
                    try:
                        assert child.container_format() == "ELF_FIRMWARE"
                        nested_rows = child.normalized_tree(
                            recurse_containers={"UEFI_FIRMWARE_VOLUME"},
                            include_resource_type=True,
                        )
                    finally:
                        child.close()
                finally:
                    if source:
                        opener._L.peare_source_destroy(source)
                    opener._L.peare_resource_destroy(resource)
                if found_partition:
                    break
            if found_partition:
                break
        assert found_partition
        assert any(row["resource_type"] == "ELF_SEGMENT" and
                   row["format"] == "UEFI_FIRMWARE_VOLUME" and row["is_container"]
                   for row in nested_rows)
        assert any(row["resource_type"] == "UEFI_FFS_FILE" for row in nested_rows)

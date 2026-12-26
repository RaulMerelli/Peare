"""Check local early-NTFS samples through the public Opener C ABI."""

import ctypes as C
import os
from pathlib import Path
import struct

import pytest

from peare_opener import _Context, _HANDLE


CASES = (
    ("PEARE_NTFS_EARLY_V1_0_SAMPLE", (1, 0), None),
    ("PEARE_NTFS_EARLY_V1_1_SAMPLE", (1, 1), "WINNT"),
    ("PEARE_NTFS_EARLY_V1_2_SAMPLE", (1, 2), "WINNT35"),
)


def _volume_version(path):
    with path.open("rb") as sample:
        boot = sample.read(512)
        if len(boot) != 512 or boot[3:11] != b"NTFS    ":
            raise AssertionError("Expected a raw NTFS volume")
        bytes_per_sector = struct.unpack_from("<H", boot, 0x0B)[0]
        sectors_per_cluster = boot[0x0D]
        if bytes_per_sector != 512 or sectors_per_cluster == 0:
            raise AssertionError("Expected a 512-byte-sector NTFS volume")
        cluster_size = bytes_per_sector * sectors_per_cluster
        mft_lcn = struct.unpack_from("<Q", boot, 0x30)[0]
        record_code = struct.unpack_from("<b", boot, 0x40)[0]
        if record_code == 0 or record_code < -20:
            raise AssertionError("Invalid MFT record size")
        record_size = (record_code * cluster_size if record_code > 0
                       else 1 << -record_code)
        record_offset = mft_lcn * cluster_size + 3 * record_size
        if record_offset + record_size > path.stat().st_size:
            raise AssertionError("MFT record 3 is outside the sample")
        sample.seek(record_offset)
        record = bytearray(sample.read(record_size))

    if record[:4] != b"FILE" or bytes_per_sector != 512:
        raise AssertionError("Unsupported early NTFS MFT bootstrap")
    usa_offset, usa_count = struct.unpack_from("<HH", record, 4)
    if usa_count < 2 or usa_offset + usa_count * 2 > len(record):
        raise AssertionError("Invalid MFT update sequence array")
    sequence = record[usa_offset:usa_offset + 2]
    for index in range(1, usa_count):
        trailer = index * bytes_per_sector - 2
        if record[trailer:trailer + 2] != sequence:
            raise AssertionError("MFT update sequence check failed")
        record[trailer:trailer + 2] = record[
            usa_offset + index * 2:usa_offset + index * 2 + 2
        ]

    offset = struct.unpack_from("<H", record, 0x14)[0]
    while offset + 24 <= len(record):
        attr_type, attr_size = struct.unpack_from("<II", record, offset)
        if attr_type == 0xFFFFFFFF:
            break
        if attr_size < 24 or offset + attr_size > len(record):
            raise AssertionError("Invalid MFT attribute extent")
        if attr_type == 0x70 and record[offset + 8] == 0:
            value_size = struct.unpack_from("<I", record, offset + 16)[0]
            value_offset = struct.unpack_from("<H", record, offset + 20)[0]
            value = record[offset + value_offset:offset + value_offset + value_size]
            if len(value) < 10:
                raise AssertionError("Short $VOLUME_INFORMATION value")
            return value[8], value[9]
        offset += attr_size
    raise AssertionError("$VOLUME_INFORMATION not found in MFT record 3")


def _open_child(opener, name):
    for folder in range(opener.folder_count()):
        for index in range(opener.resource_count(folder)):
            resource = _HANDLE()
            if opener._L.peare_opener_open_resource_at(
                    opener._h, folder, index, C.byref(resource)) != 0:
                continue
            try:
                context = _Context()
                if opener._L.peare_resource_get_context(resource,
                                                        C.byref(context)) != 0:
                    continue
                identifier = context.identifier_utf8.to_bytes().decode("utf-8", "replace")
                is_container = bool(context.is_container)
                opener._L.peare_resource_context_free(C.byref(context))
                if identifier.casefold() != name.casefold() or not is_container:
                    continue
                source = _HANDLE()
                if opener._L.peare_resource_get_source(
                        resource, C.byref(source)) != 0:
                    return None
                try:
                    return opener._lib._open_source(source, opener._password)
                finally:
                    opener._L.peare_source_destroy(source)
            finally:
                opener._L.peare_resource_destroy(resource)
    return None


@pytest.mark.parametrize(("env_name", "version", "directory"), CASES)
def test_early_ntfs_directory_and_file_read(peare_lib, env_name, version, directory):
    raw_path = os.environ.get(env_name)
    if not raw_path:
        pytest.skip(f"Set {env_name} to a local raw NTFS volume sample")
    sample = Path(raw_path)
    assert sample.is_file()
    assert _volume_version(sample) == version

    opener = peare_lib.open_file(str(sample))
    assert opener is not None
    with opener:
        assert opener.container_format() == "NTFS"
        root_rows = opener.normalized_tree(recurse_containers=False)
        if directory is None:
            assert root_rows == []
            return
        assert directory.casefold() in {row["path"].casefold() for row in root_rows}
        child = _open_child(opener, directory)
        assert child is not None
        try:
            rows = child.normalized_tree(recurse_containers=False)
            file_row = next(row for row in rows
                            if row["path"].casefold() == "256color.bmp")
            data = child.read_member_bytes("256COLOR.BMP", max_size=1024 * 1024)
            assert len(data) == file_row["size"]
            assert data.startswith(b"BM")
        finally:
            child.close()

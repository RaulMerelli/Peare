"""Exercise UPX executable unpacking through the public Opener ABI."""

from pathlib import Path
import struct

import pytest


REPO = Path(__file__).resolve().parents[1]
FIXTURES = REPO / "tests" / "formats" / "upx" / "fixtures"
@pytest.mark.parametrize(("fixture_name", "original_name"), [
    ("sample-win32-packed.exe", "sample-win32-original.exe"),
    ("sample-win64-nrv2b.exe", "sample-win64-original.exe"),
    ("sample-win64-nrv2d.exe", "sample-win64-original.exe"),
    ("sample-win64-lzma.exe", "sample-win64-original.exe"),
    ("sample-data-nrv2b.exe", "sample-data-original.exe"),
    ("sample-data-nrv2d.exe", "sample-data-original.exe"),
    ("sample-data-nrv2e.exe", "sample-data-original.exe"),
    ("sample-resource-packed.exe", "sample-resource-original.exe"),
    ("sample-exports-packed.dll", "sample-exports-original.dll"),
])
def test_upx_pe_is_unpacked_and_opened_as_a_nested_pe(peare_lib, fixture_name, original_name):
    fixture = FIXTURES / fixture_name
    original = FIXTURES / original_name
    opener = peare_lib.open_file(str(fixture))
    assert opener is not None, (
        f"{fixture}: {peare_lib.status_message(peare_lib.last_open_status)} "
        f"({peare_lib.last_open_status}) using {peare_lib._lib._name}"
    )
    with opener:
        assert opener.container_format() == "UPX"
        tree = opener.normalized_tree(include_resource_type=True)
        unpacked = next(row for row in tree if row["resource_type"] == "UPX_EXECUTABLE")
        assert unpacked["is_container"]
        assert unpacked["format"] == "PE"
        assert unpacked["size"] == original.stat().st_size
        if fixture_name == "sample-data-nrv2b.exe":
            unpacked_bytes = opener.read_member_bytes(fixture.name + ".unpacked")
        text = next(row for row in tree if row["path"].endswith(".text"))
    original_opener = peare_lib.open_file(str(original))
    assert original_opener is not None
    with original_opener:
        original_tree = original_opener.normalized_tree(include_resource_type=True)
        original_text = next(row for row in original_tree if row["path"].endswith(".text"))
        assert text["sha256"] == original_text["sha256"]
        if fixture_name == "sample-data-nrv2b.exe":
            assert unpacked_bytes == original.read_bytes()


def _pe_exports(data):
    pe_offset = struct.unpack_from("<I", data, 0x3c)[0]
    assert data[pe_offset:pe_offset + 4] == b"PE\0\0"
    section_count = struct.unpack_from("<H", data, pe_offset + 6)[0]
    optional_size = struct.unpack_from("<H", data, pe_offset + 20)[0]
    optional = pe_offset + 24
    magic = struct.unpack_from("<H", data, optional)[0]
    directories = optional + (96 if magic == 0x10b else 112)
    export_rva, export_size = struct.unpack_from("<II", data, directories)
    assert export_rva and export_size
    section_table = optional + optional_size
    sections = []
    for index in range(section_count):
        offset = section_table + index * 40
        virtual_size, rva, raw_size, raw_offset = struct.unpack_from("<IIII", data, offset + 8)
        sections.append((rva, max(virtual_size, raw_size), raw_size, raw_offset))

    def rva_offset(rva, size):
        for section_rva, virtual_size, raw_size, raw_offset in sections:
            delta = rva - section_rva
            if 0 <= delta <= raw_size and size <= raw_size - delta and delta <= virtual_size:
                return raw_offset + delta
        raise AssertionError(f"RVA {rva:#x} is not backed by a PE section")

    directory = rva_offset(export_rva, 40)
    name_rva = struct.unpack_from("<I", data, directory + 12)[0]
    ordinal_base, function_count, name_count = struct.unpack_from("<III", data, directory + 16)
    functions_rva, names_rva, ordinals_rva = struct.unpack_from("<III", data, directory + 28)
    library_name = data[rva_offset(name_rva, 1):].split(b"\0", 1)[0]
    functions_offset = rva_offset(functions_rva, function_count * 4)
    names_offset = rva_offset(names_rva, name_count * 4)
    ordinals_offset = rva_offset(ordinals_rva, name_count * 2)
    functions = list(struct.unpack_from(f"<{function_count}I", data, functions_offset))
    names = list(struct.unpack_from(f"<{name_count}I", data, names_offset))
    ordinals = list(struct.unpack_from(f"<{name_count}H", data, ordinals_offset))
    named = {}
    for name_rva, ordinal in zip(names, ordinals):
        name = data[rva_offset(name_rva, 1):].split(b"\0", 1)[0]
        named.setdefault(ordinal, []).append(name)
    return library_name, ordinal_base, tuple(
        (ordinal_base + index, tuple(sorted(named.get(index, ()))), target)
        for index, target in enumerate(functions)
    )


def test_upx_preserves_exports_and_resource_payloads(peare_lib):
    packed = FIXTURES / "sample-exports-packed.dll"
    original = FIXTURES / "sample-exports-original.dll"
    opener = peare_lib.open_file(str(packed))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        restored = opener.read_member_bytes(packed.name + ".unpacked")
    assert _pe_exports(restored) == _pe_exports(original.read_bytes())

    packed = FIXTURES / "sample-resource-packed.exe"
    original = FIXTURES / "sample-resource-original.exe"
    packed_opener = peare_lib.open_file(str(packed))
    original_opener = peare_lib.open_file(str(original))
    assert packed_opener is not None
    assert original_opener is not None
    with packed_opener, original_opener:
        packed_tree = packed_opener.normalized_tree(include_resource_type=True)
        original_tree = original_opener.normalized_tree(include_resource_type=True)
    packed_version = next(row for row in packed_tree if row["resource_type"] == "RT_VERSION")
    original_version = next(row for row in original_tree if row["resource_type"] == "RT_VERSION")
    assert packed_version["path"].endswith(".rsrc/RT_VERSION/#1/#1033/#1")
    assert packed_version["sha256"] == original_version["sha256"]


def test_upx_reconstructed_pe_clears_unsupported_data_directories(peare_lib):
    packed = FIXTURES / "sample-win32-packed.exe"
    opener = peare_lib.open_file(str(packed))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        restored = opener.read_member_bytes(packed.name + ".unpacked")

    pe_offset = struct.unpack_from("<I", restored, 0x3c)[0]
    optional_offset = pe_offset + 24
    magic = struct.unpack_from("<H", restored, optional_offset)[0]
    directories = optional_offset + (96 if magic == 0x10b else 112)
    assert struct.unpack_from("<II", restored, directories + 11 * 8) == (0, 0)
    assert struct.unpack_from("<II", restored, directories + 12 * 8) == (0, 0)


def test_uncompressed_pe_is_not_misidentified_as_upx(peare_lib):
    opener = peare_lib.open_file(str(FIXTURES / "sample-win64-original.exe"))
    assert opener is not None
    with opener:
        assert opener.container_format() == "PE"

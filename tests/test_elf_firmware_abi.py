"""Exercise ARM ELF firmware parsing through the public Opener C ABI."""

import os
import struct
from pathlib import Path

import pytest


ROOT = Path(__file__).resolve().parents[1]
FIXTURE_DIR = ROOT / "tests" / "formats" / "elf-firmware" / "fixtures"
FIXTURES = (
    ("arm32.elf", 32, 40),
    ("aarch64.elf", 64, 183),
)


@pytest.mark.parametrize(("name", "bits", "machine"), FIXTURES)
def test_firmware_elf_headers_and_load_segments_are_exact(peare_lib, name, bits, machine):
    path = FIXTURE_DIR / name
    original = path.read_bytes()
    opener = peare_lib.open_file(str(path))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        assert opener.container_format() == "ELF_FIRMWARE"
        rows = opener.normalized_tree(include_resource_type=True)
        assert "ELF_HEADER" in {row["resource_type"] for row in rows}
        assert "ELF_PROGRAM_HEADER" in {row["resource_type"] for row in rows}
        assert "ELF_SEGMENT" in {row["resource_type"] for row in rows}

        header_size = 64 if bits == 64 else 52
        assert opener.read_member_bytes("ELF header") == original[:header_size]
        assert struct.unpack_from("<H", original, 18)[0] == machine

        phoff = int.from_bytes(original[32:40], "little") if bits == 64 else int.from_bytes(original[28:32], "little")
        phentsize = int.from_bytes(original[54:56], "little") if bits == 64 else int.from_bytes(original[42:44], "little")
        phnum = int.from_bytes(original[56:58], "little") if bits == 64 else int.from_bytes(original[44:46], "little")
        segments = [row for row in rows if row["resource_type"] == "ELF_SEGMENT"]
        load_segments = []
        for index in range(phnum):
            start = phoff + index * phentsize
            header = original[start:start + phentsize]
            kind = int.from_bytes(header[0:4], "little")
            offset = int.from_bytes(header[8:16], "little") if bits == 64 else int.from_bytes(header[4:8], "little")
            file_size = int.from_bytes(header[32:40], "little") if bits == 64 else int.from_bytes(header[16:20], "little")
            if kind == 1 and file_size:
                load_segments.append(original[offset:offset + file_size])
        assert load_segments
        actual_segments = [opener.read_member_bytes(row["path"]) for row in segments]
        assert all(segment in actual_segments for segment in load_segments)

        shoff = int.from_bytes(original[40:48], "little") if bits == 64 else int.from_bytes(original[32:36], "little")
        shentsize = int.from_bytes(original[58:60], "little") if bits == 64 else int.from_bytes(original[46:48], "little")
        shnum = int.from_bytes(original[60:62], "little") if bits == 64 else int.from_bytes(original[48:50], "little")
        section_payloads = []
        for index in range(shnum):
            start = shoff + index * shentsize
            header = original[start:start + shentsize]
            kind = int.from_bytes(header[4:8], "little")
            offset = int.from_bytes(header[24:32], "little") if bits == 64 else int.from_bytes(header[16:20], "little")
            size = int.from_bytes(header[32:40], "little") if bits == 64 else int.from_bytes(header[20:24], "little")
            if kind not in (0, 8) and size:
                section_payloads.append(original[offset:offset + size])
        actual_sections = [opener.read_member_bytes(row["path"]) for row in rows
                           if row["resource_type"] == "ELF_SECTION"]
        assert section_payloads
        assert all(section in actual_sections for section in section_payloads)


def test_elf_firmware_detection_ignores_filename_extension(peare_lib, tmp_path):
    renamed = tmp_path / "firmware.dat"
    renamed.write_bytes((FIXTURE_DIR / "arm32.elf").read_bytes())
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "ELF_FIRMWARE"


def test_elf64_em_arm_variant_if_configured(peare_lib):
    sample_path = os.environ.get("PEARE_ELF64_ARM_LOCAL_SAMPLE")
    if not sample_path:
        pytest.skip("Set PEARE_ELF64_ARM_LOCAL_SAMPLE to a local authentic ELF64/EM_ARM sample")

    opener = peare_lib.open_file(sample_path)
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        assert opener.container_format() == "ELF_FIRMWARE"
        header = Path(sample_path).read_bytes()[:64]
        assert header[:5] == b"\x7fELF\x02"
        assert struct.unpack_from("<H", header, 18)[0] == 40
        rows = opener.normalized_tree(include_resource_type=True)
        assert "ELF_HEADER" in {row["resource_type"] for row in rows}
        assert "ELF_PROGRAM_HEADER" in {row["resource_type"] for row in rows}

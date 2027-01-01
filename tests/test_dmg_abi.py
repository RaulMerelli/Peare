"""Read an independently generated UDIF disk image through the public ABI."""

import hashlib
import plistlib
import shutil
import struct
import zlib
from pathlib import Path

ROOT = Path(__file__).parent / "formats" / "dmg"
FIXTURE = ROOT / "fixtures" / "udif-zlib-mbr-fat.dmg"
FIXTURE_SHA256 = "cdcb4d6d460f03c0f293b549f51e0f45b378b4e86947c5154d1b47e7234a37e1"
INPUTS = ROOT / "inputs"
HDIUTIL_PARTITION_SHA256 = "7b690cc4399a18b732d4cb9fedcd3580aebf760847be7fa5bff939c7e9851200"
HDIUTIL_SAMPLES = (
    ("udif-udro-stored.dmg", "23677ce8567ca3881217ad887f2400fd7b12c14db46cd2ac5490ce4c523144cf"),
    ("udif-udzo-zlib.dmg", "f426c4989467f984374d5fd4fc05d0cf077addbcdd9e5b2e1a392ce4e17aa07f"),
    ("udif-udbz-bzip2.dmg", "75de9d0ccb77ea326a3d154a5c39fb2d9ae9869774b3f20988ce52e4fdbfe000"),
    ("udif-ulmo-xz.dmg", "d49f0529816469faed165362a8b637cd094a5ef6bbe4de74f67ec5f328f533d6"),
)
LZFSE_SAMPLE = ROOT / "fixtures" / "udif-ulfo-lzfse.dmg"
LZFSE_SAMPLE_SHA256 = "8a12fddd17e354a94b000f477f5eaf3803cc2a209ea5e594752eb22852ed0a60"
LZFSE_MBR_SHA256 = "5722f3ab575da068dc3c0abac442a2b8f94e52a6777e9343d72065d5ded1afbc"


def test_dmg_udco_adc_sample_dispatches_to_hfs(peare_lib):
    sample = ROOT / "fixtures" / "udif-udco-adc.dmg"
    assert hashlib.sha256(sample.read_bytes()).hexdigest() == (
        "fa5d28d497a5ab1063f946386280aec60c925f9de2a73585306bb7b60a91feb4"
    )
    with peare_lib.open_file(str(sample)) as opener:
        assert opener.container_format() == "DMG"
        rows = {row["path"]: row for row in opener.normalized_tree(max_depth=16)}
    assert rows["UDIF block 5/hello.txt"]["sha256"] == (
        "c6ced9f772ab08b591a1d3a1057bf4fd267ab64b1536d170f61722afb16677de"
    )
    assert rows["UDIF block 5/sub/nested.txt"]["sha256"] == (
        "414f8e9fd34ff68f66cbdab5ec63a5e738aa107f3454fa7edb51f49528abf9c6"
    )


def test_dmg_udif_zlib_mbr_dispatches_to_fat(peare_lib):
    assert hashlib.sha256(FIXTURE.read_bytes()).hexdigest() == FIXTURE_SHA256
    with peare_lib.open_file(str(FIXTURE)) as opener:
        assert opener.container_format() == "DMG"
        rows = {row["path"]: row for row in opener.normalized_tree(max_depth=16)}

    assert rows["UDIF block 2"]["format"] == "FAT"
    assert rows["UDIF block 2"]["is_container"]
    expected = {
        "UDIF block 2/inputs/hello.txt": INPUTS / "hello.txt",
        "UDIF block 2/inputs/nested/detail.txt": INPUTS / "nested" / "detail.txt",
    }
    for path, source in expected.items():
        assert path in rows
        data = source.read_bytes().replace(b"\r\n", b"\n")
        assert rows[path]["size"] == len(data)
        assert rows[path]["sha256"] == hashlib.sha256(data).hexdigest()


def test_dmg_detection_does_not_depend_on_extension(peare_lib, tmp_path):
    image = tmp_path / "disk-image"
    shutil.copyfile(FIXTURE, image)
    with peare_lib.open_file(str(image)) as opener:
        assert opener.container_format() == "DMG"
        rows = {row["path"] for row in opener.normalized_tree(max_depth=16)}
    assert "UDIF block 2/inputs/hello.txt" in rows


def test_hdiutil_udif_compression_variants_match_independent_fat_partition(
        peare_lib, tmp_path):
    for name, sample_sha256 in HDIUTIL_SAMPLES:
        sample = ROOT / "fixtures" / name
        assert hashlib.sha256(sample.read_bytes()).hexdigest() == sample_sha256
        extensionless = tmp_path / name.removesuffix(".dmg")
        shutil.copyfile(sample, extensionless)
        opener = peare_lib.open_file(str(extensionless))
        assert opener is not None, (
            f"{name}: {peare_lib.status_message(peare_lib.last_open_status)}"
        )
        with opener:
            assert opener.container_format() == "DMG"
            rows = {row["path"] for row in opener.normalized_tree(max_depth=16)}
            assert "UDIF block 3/Documents/Field notes.txt" in rows
            partition = opener.read_member_bytes("UDIF block 3")
        assert len(partition) == 1_474_560
        assert hashlib.sha256(partition).hexdigest() == HDIUTIL_PARTITION_SHA256


def test_dmg_lzfse_v2_sample_matches_independent_fat_partition(peare_lib):
    assert hashlib.sha256(LZFSE_SAMPLE.read_bytes()).hexdigest() == LZFSE_SAMPLE_SHA256
    image = LZFSE_SAMPLE.read_bytes()
    trailer = image[-512:]
    data_fork_offset = struct.unpack_from(">Q", trailer, 24)[0]
    xml_offset, xml_length = struct.unpack_from(">QQ", trailer, 216)
    plist = plistlib.loads(image[xml_offset:xml_offset + xml_length])
    lzfse_magics = set()
    for entry in plist["resource-fork"]["blkx"]:
        data = entry["Data"]
        data_start = struct.unpack_from(">Q", data, 24)[0]
        run_count = struct.unpack_from(">I", data, 200)[0]
        for index in range(run_count):
            run_type, _, _, offset, length = struct.unpack_from(
                ">I4xQQQQ", data, 204 + index * 40
            )
            if run_type == 0x80000007:
                payload = image[
                    data_fork_offset + data_start + offset:
                    data_fork_offset + data_start + offset + length
                ]
                lzfse_magics.add(payload[:4])
    assert lzfse_magics == {b"bvxn", b"bvx2"}

    opener = peare_lib.open_file(str(LZFSE_SAMPLE))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        assert opener.container_format() == "DMG"
        rows = {row["path"] for row in opener.normalized_tree(max_depth=16)}
        assert "UDIF block 3/Documents/Field notes.txt" in rows
        mbr = opener.read_member_bytes("UDIF block 1")
        partition = opener.read_member_bytes("UDIF block 3")
    assert len(mbr) == 512
    assert hashlib.sha256(mbr).hexdigest() == LZFSE_MBR_SHA256
    assert len(partition) == 1_474_560
    assert hashlib.sha256(partition).hexdigest() == HDIUTIL_PARTITION_SHA256


def test_dmg_rejects_bad_blkx_crc_when_master_crc_is_valid(peare_lib, tmp_path):
    image = bytearray((ROOT / "fixtures" / "udif-udzo-zlib.dmg").read_bytes())
    trailer = bytearray(image[-512:])
    xml_offset, xml_length = struct.unpack_from(">QQ", trailer, 216)
    plist = plistlib.loads(image[xml_offset:xml_offset + xml_length])
    entries = plist["resource-fork"]["blkx"]
    first_map = bytearray(entries[0]["Data"])
    first_map[72] ^= 1
    entries[0]["Data"] = bytes(first_map)
    master_data = b"".join(entry["Data"][72:76] for entry in entries)
    struct.pack_into(">I", trailer, 360, zlib.crc32(master_data))

    xml = plistlib.dumps(plist, fmt=plistlib.FMT_XML, sort_keys=False)
    struct.pack_into(">Q", trailer, 224, len(xml))
    damaged = bytes(image[:xml_offset]) + xml + bytes(image[xml_offset + xml_length:-512]) + trailer
    path = tmp_path / "bad-blkx-checksum.dmg"
    path.write_bytes(damaged)

    opener = peare_lib.open_file(str(path))
    assert opener is None

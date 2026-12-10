"""Exercise Qualcomm SBL1 parsing through the public Opener C ABI."""

import os
import struct
from pathlib import Path

import pytest


ROOT = Path(__file__).resolve().parents[1]
FIXTURE = ROOT / "tests" / "formats" / "qualcomm-sbl1" / "fixtures" / "sbl1-unsigned.mbn"


def test_sbl1_sections_are_exposed_byte_exactly_through_public_abi(peare_lib):
    original = FIXTURE.read_bytes()
    opener = peare_lib.open_file(str(FIXTURE))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        assert opener.container_format() == "SBL1"
        tree = opener.normalized_tree(include_resource_type=True)
        assert {row["resource_type"] for row in tree} == {"SBL1_HEADER", "SBL1_CODE"}

        image_size, code_size = struct.unpack_from("<II", original, 0x1C)
        assert image_size == code_size
        assert opener.read_member_bytes("SBL1 header (80 bytes)") == original[:80]
        assert opener.read_member_bytes("SBL1 code") == original[80:80 + code_size]
        assert 80 + image_size == len(original)


def test_sbl1_detection_uses_content_not_extension(peare_lib, tmp_path):
    renamed = tmp_path / "firmware.dat"
    renamed.write_bytes(FIXTURE.read_bytes())
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "SBL1"


def test_sbl1_real_signed_sample_if_configured(peare_lib):
    sample_path = os.environ.get("PEARE_SBL1_LOCAL_SAMPLE")
    if not sample_path:
        pytest.skip("Set PEARE_SBL1_LOCAL_SAMPLE to a local authentic SBL1 sample")

    original = Path(sample_path).read_bytes()
    opener = peare_lib.open_file(sample_path)
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        assert opener.container_format() == "SBL1"
        rows = opener.normalized_tree(include_resource_type=True)
        kinds = {row["resource_type"] for row in rows}
        assert {"SBL1_HEADER", "SBL1_CODE", "SBL1_SIGNATURE",
                "SBL1_CERTIFICATE_CHAIN"}.issubset(kinds)
        reconstructed = b"".join(
            opener.read_member_bytes(row["path"]) for row in sorted(
                rows,
                key=lambda item: {
                    "SBL1_HEADER": 0,
                    "SBL1_CODE": 1,
                    "SBL1_SIGNATURE": 2,
                    "SBL1_CERTIFICATE_CHAIN": 3,
                    "SBL1_IMAGE_PADDING": 4,
                    "SBL1_PARTITION_PADDING": 5,
                }[item["resource_type"]],
            )
        )
        assert reconstructed == original

"""Validate authentic Veeam VBK samples through the public Opener ABI."""

import hashlib
import os
from pathlib import Path

import pytest


_EXPECTED = {
    "test9.vbk": {
        "DEV__dev_nvme1n1": (
            4_194_304,
            "337350cac29d2ed34c23ce9fc675950badf85fd2b694791abe6999d36f0dc1b3",
        ),
        "summary.xml": (
            8_933,
            "d2b8f4d08e57a44b817b57d9c03e670c292e5a21e91fb5895b51e923781175e8",
        ),
    },
    "test13.vbk": {
        "digest_47d9f323-442b-433d-bd4f-1ecb3fa97351": (
            4_600,
            "d6f9dced7c58628a4648e1a5ed349609f11cefb0ac6721c35c5f943ac18aaf10",
        ),
        "8b14f74c-360d-4d7a-98f7-7f4c5e737eb7": (
            3_228_160,
            "e9ed281cf9c2fe1745e4eb9c926c1a64bd47569c48be511c5fdf6fd5793e5a77",
        ),
        "GuestMembers.xml": (
            267,
            "18228ae41c1e7ddb23ee6cfe49c9e2c1cdfe99393b45f20d7fbbdb5d247938b4",
        ),
        "BackupComponents.xml": (
            12_465,
            "a9615b1cbce437074235ac194681d42e1f018f1c804277293dc24d4dd90eb504",
        ),
        "summary.xml": (
            44_654,
            "c93e3460a4495a96047fd8c1c80c3169782207e106cc3b5f5d9b5edae68eb3d9",
        ),
    },
}


@pytest.mark.parametrize("filename", sorted(_EXPECTED))
def test_veeam_vbk_tree_and_payload_hashes(peare_lib, filename):
    sample_dir = os.environ.get("PEARE_VBK_SAMPLE_DIR")
    if not sample_dir:
        pytest.skip("Set PEARE_VBK_SAMPLE_DIR to the local authentic VBK samples")
    sample = Path(sample_dir) / filename
    if not sample.is_file():
        pytest.skip(f"Local VBK sample is unavailable: {sample}")

    opener = peare_lib.open_file(str(sample))
    assert opener is not None, sample
    with opener:
        assert opener.container_format() == "VEEAM_VBK"
        tree = opener.normalized_tree(recurse_containers=False)
        actual_names = {
            Path(row["path"].replace("\\", "/")).name for row in tree
        }
        assert actual_names == set(_EXPECTED[filename])
        for name, (expected_size, expected_hash) in _EXPECTED[filename].items():
            payload = opener.read_member_bytes(name)
            assert len(payload) == expected_size
            assert hashlib.sha256(payload).hexdigest() == expected_hash

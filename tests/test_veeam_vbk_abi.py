"""Validate authentic Veeam VBK samples through the public Opener ABI."""

import hashlib
import os
import shutil
from pathlib import Path

import pytest


_GEN9_ROOT = (
    "6745a759-2205-4cd2-b172-8ec8f7e60ef8 "
    "(78a5467d-87f5-8540-9a84-7569ae2849ad_2d1bb20f-49c1-485d-a689-696693713a5a)"
)
_GEN13_ROOT = (
    "6745a759-2205-4cd2-b172-8ec8f7e60ef8 "
    "(3c834d56-37ac-8bd3-b946-30113c55c4b5)"
)

_EXPECTED = {
    "test9.vbk": {
        f"{_GEN9_ROOT}/DEV__dev_nvme1n1": (
            4_194_304,
            "337350cac29d2ed34c23ce9fc675950badf85fd2b694791abe6999d36f0dc1b3",
        ),
        f"{_GEN9_ROOT}/summary.xml": (
            8_933,
            "d2b8f4d08e57a44b817b57d9c03e670c292e5a21e91fb5895b51e923781175e8",
        ),
    },
    "test13.vbk": {
        f"{_GEN13_ROOT}/digest_47d9f323-442b-433d-bd4f-1ecb3fa97351": (
            4_600,
            "d6f9dced7c58628a4648e1a5ed349609f11cefb0ac6721c35c5f943ac18aaf10",
        ),
        f"{_GEN13_ROOT}/8b14f74c-360d-4d7a-98f7-7f4c5e737eb7": (
            3_228_160,
            "e9ed281cf9c2fe1745e4eb9c926c1a64bd47569c48be511c5fdf6fd5793e5a77",
        ),
        f"{_GEN13_ROOT}/GuestMembers.xml": (
            267,
            "18228ae41c1e7ddb23ee6cfe49c9e2c1cdfe99393b45f20d7fbbdb5d247938b4",
        ),
        f"{_GEN13_ROOT}/BackupComponents.xml": (
            12_465,
            "a9615b1cbce437074235ac194681d42e1f018f1c804277293dc24d4dd90eb504",
        ),
        f"{_GEN13_ROOT}/summary.xml": (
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
        actual_paths = {row["path"].replace("\\", "/") for row in tree}
        assert actual_paths == set(_EXPECTED[filename])
        names = {Path(path).name for path in _EXPECTED[filename]}
        assert len(names) == len(_EXPECTED[filename])
        for path, (expected_size, expected_hash) in _EXPECTED[filename].items():
            payload = opener.read_member_bytes(Path(path).name)
            assert len(payload) == expected_size
            assert hashlib.sha256(payload).hexdigest() == expected_hash
        if filename == "test9.vbk":
            nested_tree = opener.normalized_tree()
            nested_file = next(
                row for row in nested_tree if row["path"].endswith("/file.txt")
            )
            assert nested_file["size"] == 78
            assert nested_file["sha256"] == (
                "568f752826d47285aba097b3b70a956e77b8925ed7954af15c44d4853f6981d5"
            )


def test_veeam_vbk_detection_ignores_filename_extension(peare_lib, tmp_path):
    sample_dir = os.environ.get("PEARE_VBK_SAMPLE_DIR")
    if not sample_dir:
        pytest.skip("Set PEARE_VBK_SAMPLE_DIR to the local authentic VBK samples")
    sample = Path(sample_dir) / "test9.vbk"
    if not sample.is_file():
        pytest.skip(f"Local VBK sample is unavailable: {sample}")

    renamed = tmp_path / "backup.bin"
    shutil.copyfile(sample, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "VEEAM_VBK"
        assert len(opener.normalized_tree(recurse_containers=False)) == 2


def test_veeam_vbk_rejects_short_header(peare_lib, tmp_path):
    malformed = tmp_path / "short-header.bin"
    malformed.write_bytes(b"\0" * 32)
    assert peare_lib.open_file(str(malformed)) is None

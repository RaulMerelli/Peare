"""Verify EPOC SIS and Symbian SIS/SISX samples through the public Opener ABI."""

import hashlib
from pathlib import Path
import shutil

import pytest


FIXTURES = Path(__file__).parent / "formats" / "symbian-sis" / "fixtures"
CASES = (
    ("sayanagn.sis", (("system/libs/sayanagn.rsy", 20780,
                       "84c3330e897fda93f5cabda3c3767da88c3748e24c4bc9456388db8f6e95994c"),)),
    ("sayancnt.sis", (("system/libs/sayancnt.rsy", 20608,
                       "02a8a03f7b849fb1ee9d03b45d9197d9f5505f0d6b4b81325a728d9431e6e8fb"),)),
    ("hello_sis.sis", (("sys/bin/hello.exe", 3588,
                        "1a25bc1dbc2c5aaed1333e8c606d0d3c6ad6ed5cc2ffd836e6b1a3e42c65b50b"),)),
    ("hello_sisx.sisx", (("sys/bin/hello.exe", 3588,
                          "1a25bc1dbc2c5aaed1333e8c606d0d3c6ad6ed5cc2ffd836e6b1a3e42c65b50b"),)),
    ("hello_reg.sis", (
        ("private/10003a3f/import/apps/hello_reg.rsc", 67,
         "c9d15ec189efc12678c91ca90995d6ecd54827ebebf8bc923b91de4417194367"),
        ("sys/bin/hello.exe", 3588,
         "1a25bc1dbc2c5aaed1333e8c606d0d3c6ad6ed5cc2ffd836e6b1a3e42c65b50b"),
    )),
    ("exp51_gui.sis", (
        ("private/10003a3f/import/apps/gui_reg.rsc", 85,
         "12cddf81ae90b93712b35c10f08e76431c9fffa1165370a52d6c3cc0b37500c8"),
        ("resource/apps/gui.rsc", 109,
         "31e7f9e40064f75ed7b7d2b0ce0c4ae71abc07cdcfdd212a53fe2c67be627fd8"),
        ("sys/bin/gui.exe", 4990,
         "779bb1b8729bda119cec3f49ff271019e85683d0fe81b4f0bfb49ec82e9edfb9"),
    )),
)


@pytest.mark.parametrize("filename, expected", CASES)
def test_sis_samples_open_and_preserve_every_payload(peare_lib, tmp_path, filename, expected):
    fixture = FIXTURES / filename
    opener = peare_lib.open_file(str(fixture))
    assert opener is not None, fixture
    with opener:
        assert opener.container_format() == "SYMBIAN_SIS"
        rows = opener.normalized_tree(recurse_containers=False, include_resource_type=True)
    assert rows == [{
        "path": path,
        "size": size,
        "is_container": False,
        "format": "UNKNOWN",
        "sha256": sha256,
        "resource_type": "SYMBIAN_SIS_FILE",
    } for path, size, sha256 in expected]

    for path, size, sha256 in expected:
        with peare_lib.open_file(str(fixture)) as reopened:
            payload = reopened.read_member_bytes(path.rsplit("/", 1)[-1])
        assert len(payload) == size
        assert hashlib.sha256(payload).hexdigest() == sha256

    renamed = tmp_path / "package.data"
    shutil.copyfile(fixture, renamed)
    with peare_lib.open_file(str(renamed)) as reopened:
        assert reopened.container_format() == "SYMBIAN_SIS"

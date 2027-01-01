import hashlib
import shutil
from pathlib import Path

from conftest import ROOT


FIXTURES = ROOT / "tests" / "formats" / "resx" / "fixtures"
SAMPLE = FIXTURES / "TypedAndReferenced.resx"
PROJECT_SAMPLE = FIXTURES / "Game.resx"
LINKED_ICON = ROOT / "tests" / "formats" / "resx" / "refs" / "linked-icon.ico"


def test_resx_typed_value_and_file_reference_through_public_abi(peare_lib):
    with peare_lib.open_file(str(SAMPLE)) as opener:
        rows = {
            row["path"]: row
            for row in opener.normalized_tree(include_resource_type=True)
        }
        assert rows["Data/typedPoint"]["resource_type"].startswith(
            "RESX_TYPED_VALUE (System.Drawing.Point, System.Drawing.Primitives)"
        )
        assert rows["Data/linkedIcon"]["resource_type"].startswith(
            "RESX_FILE_REF (System.Drawing.Icon, System.Drawing.Common,"
        )
        assert rows["Data/linkedIcon"]["size"] == LINKED_ICON.stat().st_size
        assert rows["Data/linkedIcon"]["sha256"] == hashlib.sha256(
            LINKED_ICON.read_bytes()
        ).hexdigest()
        assert opener.read_member_bytes("typedPoint") == b"17, 29"
        assert opener.read_member_bytes("linkedIcon") == LINKED_ICON.read_bytes()

    with peare_lib.open_file(str(PROJECT_SAMPLE)) as opener:
        rows = {
            row["path"]: row
            for row in opener.normalized_tree(include_resource_type=True)
        }
        assert rows["Data/$this.Icon"]["resource_type"].startswith(
            "RESX_BINARY (System.Drawing.Icon, System.Drawing)"
        )


def test_resx_missing_file_reference_is_reported_as_unresolved(tmp_path, peare_lib):
    isolated = tmp_path / SAMPLE.name
    shutil.copyfile(SAMPLE, isolated)

    with peare_lib.open_file(str(isolated)) as opener:
        rows = {
            row["path"]: row
            for row in opener.normalized_tree(include_resource_type=True)
        }
        assert rows["Data/linkedIcon"]["resource_type"].startswith(
            "RESX_FILE_REF_UNRESOLVED (System.Drawing.Icon, System.Drawing.Common,"
        )
        assert opener.read_member_bytes("linkedIcon").startswith(
            b"../refs/linked-icon.ico;"
        )

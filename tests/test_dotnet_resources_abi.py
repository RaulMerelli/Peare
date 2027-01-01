import hashlib
from pathlib import Path

from conftest import ROOT


SAMPLE = ROOT / "tests" / "formats" / "dotnet_resources" / "fixtures" / "Standard.resources"
USER_TYPE_SAMPLE = (
    ROOT / "tests" / "formats" / "dotnet_resources" / "fixtures" / "UserType.resources"
)
PE_SAMPLE = (
    ROOT / "tests" / "formats" / "dotnet_resources" / "fixtures" / "PeResource.resources.dll"
)
MANAGED_PE_SAMPLE = (
    ROOT / "tests" / "formats" / "dotnet_resources" / "fixtures"
    / "PeManagedResourceFixture.dll"
)


def test_dotnet_resources_records_through_public_abi(peare_lib):
    with peare_lib.open_file(str(SAMPLE)) as opener:
        assert opener.container_format() == "DOTNET_RESOURCES"
        rows = {
            row["path"]: row
            for row in opener.normalized_tree(include_resource_type=True)
        }
        assert rows["Data/answer"]["resource_type"] == "DOTNET_RESOURCES_VALUE (Int32)"
        assert rows["Data/greeting"]["resource_type"] == "DOTNET_RESOURCES_VALUE (String)"
        primitive_sizes = {
            "boolean": ("Boolean", 1), "character": ("Char", 2),
            "byte": ("Byte", 1), "sbyte": ("SByte", 1),
            "int16": ("Int16", 2), "uint16": ("UInt16", 2),
            "uint32": ("UInt32", 4), "int64": ("Int64", 8),
            "uint64": ("UInt64", 8), "single": ("Single", 4),
            "decimal": ("Decimal", 16), "date": ("DateTime", 8),
            "duration": ("TimeSpan", 8),
        }
        for name, (type_name, size) in primitive_sizes.items():
            assert rows[f"Data/{name}"]["resource_type"] == (
                f"DOTNET_RESOURCES_VALUE ({type_name})"
            )
            assert rows[f"Data/{name}"]["size"] == size
        assert rows["Data/payload.bin"]["resource_type"] == (
            "DOTNET_RESOURCES_BYTE_ARRAY (ByteArray)"
        )
        assert rows["Data/stream.bin"]["resource_type"] == (
            "DOTNET_RESOURCES_STREAM (Stream)"
        )
        assert opener.read_member_bytes("greeting") == b"hello .resources"
        assert opener.read_member_bytes("answer") == (42).to_bytes(4, "little", signed=True)
        assert opener.read_member_bytes("payload.bin") == bytes((0, 1, 2, 127, 128, 255))
        assert opener.read_member_bytes("stream.bin") == bytes((9, 8, 7, 6))


def test_dotnet_resources_detection_ignores_filename_extension(tmp_path, peare_lib):
    renamed = tmp_path / "opaque-data.bin"
    renamed.write_bytes(SAMPLE.read_bytes())
    with peare_lib.open_file(str(renamed)) as opener:
        assert opener.container_format() == "DOTNET_RESOURCES"
        assert opener.read_member_bytes("greeting") == b"hello .resources"


def test_dotnet_resources_user_type_payload_is_not_deserialized(peare_lib):
    with peare_lib.open_file(str(USER_TYPE_SAMPLE)) as opener:
        rows = opener.normalized_tree(include_resource_type=True)
        assert len(rows) == 1
        assert rows[0]["path"] == "Data/custom"
        assert rows[0]["resource_type"].startswith(
            "DOTNET_RESOURCES_SERIALIZED_OBJECT (FixturePayload,"
        )
        payload = opener.read_member_bytes("custom")
        assert len(payload) > 0
        assert payload.startswith(bytes((0, 1, 0, 0)))


def test_dotnet_resources_inside_pe_resource_is_opened_recursively(peare_lib):
    with peare_lib.open_file(str(PE_SAMPLE)) as opener:
        rows = opener.normalized_tree(include_resource_type=True)
        resource_rows = [row for row in rows if row["path"].endswith("/greeting")]
        assert len(resource_rows) == 1
        assert resource_rows[0]["resource_type"] == "DOTNET_RESOURCES_VALUE (String)"
        assert resource_rows[0]["size"] == len(b"hello .resources")


def test_dotnet_resources_inside_clr_manifest_resource_is_opened_recursively(peare_lib):
    with peare_lib.open_file(str(MANAGED_PE_SAMPLE)) as opener:
        rows = opener.normalized_tree(include_resource_type=True)
        resource_rows = [row for row in rows if row["path"].endswith("/greeting")]
        assert len(resource_rows) == 1
        assert resource_rows[0]["path"].startswith(
            ".clr/ManifestResource/PeareManagedSample.resources/"
        )
        assert resource_rows[0]["resource_type"] == "DOTNET_RESOURCES_VALUE (String)"
        assert resource_rows[0]["sha256"] == hashlib.sha256(
            b"hello .resources"
        ).hexdigest()

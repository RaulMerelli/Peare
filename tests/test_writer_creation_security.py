import ctypes as C
import hashlib
import shutil
import subprocess
from pathlib import Path

import pytest

from test_writer import (writer_lib, _HANDLE, _WriterFormat, _WriterVariant,
                         _WriterInputFile, _WriterCreateOptions, _seven_zip_executable)

ROOT = Path(__file__).resolve().parents[1]
SEED = ROOT / "tests/formats/7z/fixtures/explicit-directories.7z"

class CreationSecurity(C.Structure):
    _fields_ = [("capabilities", C.c_uint32), ("method_name", C.c_char_p)]

def query_security(library, format_id, variant=None):
    method = library.peare_writer_get_create_security
    method.argtypes = [C.c_char_p, C.c_char_p, C.POINTER(CreationSecurity)]
    method.restype = C.c_int
    value = CreationSecurity(99, b"must be cleared")
    status = method(format_id, variant, C.byref(value))
    return status, value

def creation_formats(library):
    for index in range(library.peare_writer_create_format_count()):
        value = _WriterFormat()
        assert library.peare_writer_get_create_format(index, C.byref(value)) == 0
        yield value

def creation_variants(library, format_id):
    for index in range(library.peare_writer_create_variant_count(format_id)):
        value = _WriterVariant()
        assert library.peare_writer_get_create_variant(format_id, index, C.byref(value)) == 0
        yield value.id

def test_creation_security_catalogue_and_invalid_arguments(writer_lib):
    for format in creation_formats(writer_lib):
        for variant in [None, b"", *creation_variants(writer_lib, format.id)]:
            status, value = query_security(writer_lib, format.id, variant)
            assert status == 0, (format.id, variant)
            assert value.capabilities == (3 if format.id == b"7z" else 0)
            assert value.method_name == (b"AES-256 (including file names)" if format.id == b"7z" else b"")
    for format_id, variant in [(None, None), (b"", None), (b"unknown", None), (b"7z", b"unknown")]:
        status, value = query_security(writer_lib, format_id, variant)
        assert status == 1 and value.capabilities == 0 and value.method_name == b""
    assert writer_lib.peare_writer_get_create_security(b"7z", None, None) == 1

@pytest.mark.parametrize("password", [b"", b"CreationTestPassword"])
@pytest.mark.parametrize("entry_point", ["begin", "batch"])
def test_unsupported_creation_password_never_writes_plaintext(writer_lib, tmp_path, password, entry_point):
    source = tmp_path / "input.txt"
    source.write_bytes(b"source payload must remain unchanged\n")
    payload_hash = hashlib.sha256(source.read_bytes()).digest()
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        assert writer_lib.peare_writer_set_password(writer, password) == 0
        for format in creation_formats(writer_lib):
            if format.id == b"7z":
                continue
            variant = next(creation_variants(writer_lib, format.id))
            filesystem = _WriterVariant()
            if writer_lib.peare_writer_create_filesystem_count(format.id):
                assert writer_lib.peare_writer_get_create_filesystem(format.id, 0, C.byref(filesystem)) == 0
            for existing in [False, True]:
                output = tmp_path / (format.id.decode() + ("-existing" if existing else "-new"))
                if existing:
                    shutil.copy2(SEED, output)
                before = output.read_bytes() if existing else None
                if entry_point == "begin":
                    status = writer_lib.peare_writer_create_begin_variant(writer, format.id, variant, str(output).encode())
                else:
                    options = _WriterCreateOptions(format.id, variant, filesystem.id)
                    inputs = (_WriterInputFile * 1)(_WriterInputFile(str(source).encode(), b"input.txt"))
                    status = writer_lib.peare_writer_add_files_to_ex(writer, str(output).encode(), C.byref(options), 0, inputs, 1)
                assert status == 10, (format.id, entry_point, writer_lib.peare_writer_last_error(writer))
                assert b"Password-protected creation" in writer_lib.peare_writer_last_error(writer)
                assert output.read_bytes() == before if existing else not output.exists()
        output = tmp_path / "legacy.zip"
        assert writer_lib.peare_writer_zip_begin(writer, str(output).encode()) == 10
        assert not output.exists()
        assert writer_lib.peare_writer_set_password(writer, None) == 0
        assert writer_lib.peare_writer_zip_begin(writer, str(output).encode()) == 0
        assert writer_lib.peare_writer_zip_add_file(writer, str(source).encode(), b"input.txt") == 0
        assert writer_lib.peare_writer_zip_finish(writer) == 0
    finally:
        writer_lib.peare_writer_destroy(writer)
    assert hashlib.sha256(source.read_bytes()).digest() == payload_hash

def test_all_7z_creation_variants_encrypt_names_and_payload(writer_lib, peare_lib, tmp_path):
    password_text = "Creation-\u00e8-\u65e5-2026"
    password = password_text.encode("utf-8")
    source = tmp_path / "input.txt"
    source.write_bytes(b"encrypted creation payload\n" * 4)
    expected = hashlib.sha256(source.read_bytes()).hexdigest()
    seven_zip = _seven_zip_executable()
    for index, variant in enumerate(creation_variants(writer_lib, b"7z")):
        output = tmp_path / f"encrypted-{index}.7z"
        writer = _HANDLE()
        assert writer_lib.peare_writer_create(C.byref(writer)) == 0
        try:
            assert writer_lib.peare_writer_set_password(writer, password) == 0
            options = _WriterCreateOptions(b"7z", variant, None)
            inputs = (_WriterInputFile * 1)(_WriterInputFile(str(source).encode(), b"private-name.txt"))
            status = writer_lib.peare_writer_add_files_to_ex(writer, str(output).encode(), C.byref(options), 0, inputs, 1)
            assert status == 0, (variant, writer_lib.peare_writer_last_error(writer))
        finally:
            writer_lib.peare_writer_destroy(writer)
        # Password rejection is shared by all codec variants.
        if index == 0:
            for wrong_password in [None, "incorrect"]:
                rejected = peare_lib.open_file(str(output), password=wrong_password)
                if rejected is not None:
                    rejected.close()
                assert rejected is None, variant
        with peare_lib.open_file(str(output), password=password_text) as opened:
            rows = {row["path"]: row["sha256"] for row in opened.normalized_tree()}
        assert rows == {"private-name.txt": expected}, variant
        if seven_zip:
            extracted = subprocess.run([seven_zip, "x", "-so", f"-p{password_text}", str(output), "private-name.txt"],
                                       capture_output=True, timeout=60, check=False)
            assert extracted.returncode == 0, (variant, extracted.stderr)
            assert extracted.stdout == source.read_bytes(), variant
        output.unlink()
    assert hashlib.sha256(source.read_bytes()).hexdigest() == expected

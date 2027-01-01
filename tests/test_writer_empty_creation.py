import ctypes as C
import hashlib
import json
import os
import shutil
import subprocess
import sys
import io
import bz2
import gzip
import lzma
import tarfile
import zipfile
from pathlib import Path

import pytest

from test_writer import (writer_lib, _HANDLE, _WriterCreateOptions, _WriterVariant,
                         _seven_zip_executable, _external_tool, _assert_windows_vhdx_oracle,
                         _wad_lumps, _quake_wad_lumps, _external_oracles_enabled,
                         _rpm_header, _rpm_header_tags, _rpm_string_array, _rpm_cpio_crc,
                         _ar_members, _deb_tar_payload, _tar_members)
from test_writer_creation_security import creation_formats, creation_variants, SEED
from test_gui_creation import run_creation, ROOT

EMPTY_FORMATS = (
    "zip", "tar", "cpio", "ar", "fat", "floppy", "raw-disk", "vhd", "vdi", "vhdx", "vmdk", "wad",
    "tar-gzip", "tar-bzip2", "tar-zstd", "tar-unix-compress", "tar-xz", "tar-lzma",
    "deb", "rpm", "xar", "iso", "rar", "7z", "wim", "quake-pak", "narc",
)
INPUT_REQUIRED = ("gzip", "bzip2", "zstd", "xz", "lzma", "unix-compress", "lzip", "uuencode", "ihex")
EMPTY_HINTS = {
    "quake-pak": ".pak", "narc": ".narc",
    "tar": ".tar", "tar-bzip2": ".tar.bz2;.tbz;.tbz2;.tar.bz;.tar.bzip2",
    "tar-zstd": ".tar.zst;.tzst;.tar.zstd", "tar-unix-compress": ".taz;.tar.z",
    "tar-xz": ".txz;.tar.xz", "tar-lzma": ".tar.lzma",
}

def empty_extensions(library, format_id):
    method = library.peare_writer_create_empty_extensions
    method.argtypes = [C.c_char_p]
    method.restype = C.c_char_p
    return method(format_id)

def query_capabilities(library, format_id, variant=None):
    method = library.peare_writer_get_create_capabilities
    method.argtypes = [C.c_char_p, C.c_char_p, C.POINTER(C.c_uint32)]
    method.restype = C.c_int
    value = C.c_uint32(99)
    return method(format_id, variant, C.byref(value)), value.value

def filesystems(library, format_id):
    result = []
    for index in range(library.peare_writer_create_filesystem_count(format_id)):
        value = _WriterVariant()
        assert library.peare_writer_get_create_filesystem(format_id, index, C.byref(value)) == 0
        result.append(value.id)
    return result or [None]

def create_empty(library, output, format_id, variant, filesystem):
    writer = _HANDLE()
    assert library.peare_writer_create(C.byref(writer)) == 0
    try:
        options = _WriterCreateOptions(format_id, variant, filesystem)
        status = library.peare_writer_add_files_to_ex(writer, str(output).encode(), C.byref(options), 0, None, 0)
        assert status == 0, (format_id, variant, filesystem, library.peare_writer_last_error(writer))
    finally:
        library.peare_writer_destroy(writer)

def check_empty_disk_filesystem(library, output, format_id, variant, filesystem):
    directory = os.environ.get("PEARE_SLEUTHKIT_BIN")
    tool = Path(directory or "") / "fsstat.exe"
    if not _external_oracles_enabled() or not directory or not tool.is_file():
        return False
    query = library.peare_writer_get_update_target_disk_offset
    query.argtypes = [C.c_char_p, C.c_size_t, C.POINTER(C.c_uint64)]
    query.restype = C.c_int
    offset = C.c_uint64()
    assert query(str(output).encode(), 0, C.byref(offset)) == 0
    assert offset.value % 512 == 0
    image_type = format_id if format_id in {"vhd", "vmdk"} else "raw"
    filesystem_id = filesystem or variant
    arguments = ["-i", image_type, "-f", filesystem_id.decode(), "-o", str(offset.value // 512), str(output)]
    checked = subprocess.run([str(tool), "-t", *arguments], capture_output=True, timeout=60, check=False)
    assert checked.returncode == 0 and checked.stdout.strip(), (format_id, variant, filesystem, checked.stdout, checked.stderr)
    listing = subprocess.run([str(tool.with_name("fls.exe")), *arguments], capture_output=True, timeout=60, check=False)
    assert listing.returncode == 0, (format_id, variant, filesystem, listing.stdout, listing.stderr)
    return True

def check_rpm_payload(output, codec, expected):
    data = output.read_bytes()
    _, signature_end = _rpm_header(data, 96)
    header_offset = (signature_end + 7) & ~7
    header, payload_offset = _rpm_header(data, header_offset)
    payload = data[payload_offset:]
    signature = _rpm_header_tags(data, 96)
    assert signature[1000] == [len(header) + len(payload)]
    assert signature[1004] == hashlib.md5(header + payload).digest()
    basenames = _rpm_string_array(data, header_offset, 1117)
    directories = _rpm_string_array(data, header_offset, 1118)
    indices = _rpm_header_tags(data, header_offset)[1116]
    assert len(basenames) == len(indices) == len(expected)
    paths = [(directories[index] + name).decode().lstrip("/") for index, name in zip(indices, basenames)]
    assert set(paths) == set(expected)
    assert _rpm_string_array(data, header_offset, 1124) == [b"cpio"]
    assert _rpm_string_array(data, header_offset, 1125) == [codec]
    if codec == b"none":
        cpio = payload
    elif codec == b"gzip":
        cpio = gzip.decompress(payload)
    elif codec == b"bzip2":
        cpio = bz2.decompress(payload)
    elif codec in {b"xz", b"lzma"}:
        cpio = lzma.decompress(payload, format=lzma.FORMAT_XZ if codec == b"xz" else lzma.FORMAT_ALONE)
    else:
        import zstandard
        with zstandard.ZstdDecompressor().stream_reader(io.BytesIO(payload)) as reader:
            cpio = reader.read()
    assert _rpm_cpio_crc(cpio) == expected
    return cpio

def decoded_tar_payload(output, format_id, seven_zip):
    if format_id == "tar":
        return output.read_bytes()
    if format_id == "tar-gzip":
        return gzip.decompress(output.read_bytes())
    if format_id == "tar-bzip2":
        return bz2.decompress(output.read_bytes())
    if format_id in {"tar-xz", "tar-lzma"}:
        return lzma.decompress(output.read_bytes(), format=lzma.FORMAT_XZ if format_id == "tar-xz" else lzma.FORMAT_ALONE)
    if format_id == "tar-zstd":
        import zstandard
        with output.open("rb") as source, zstandard.ZstdDecompressor().stream_reader(source) as reader:
            return reader.read()
    if not seven_zip:
        return None
    decoded = subprocess.run([seven_zip, "x", "-so", "-tZ", str(output)], capture_output=True, timeout=60, check=False)
    assert decoded.returncode == 0, decoded.stderr
    return decoded.stdout

def test_empty_creation_capabilities_match_every_advertised_variant(writer_lib):
    formats = list(creation_formats(writer_lib))
    assert {value.id.decode() for value in formats} == set(EMPTY_FORMATS + INPUT_REQUIRED)
    for format in formats:
        for variant in [None, b"", *creation_variants(writer_lib, format.id)]:
            expected = 3 if format.id.decode() in EMPTY_HINTS else int(format.id.decode() in EMPTY_FORMATS)
            if format.id.decode() in EMPTY_FORMATS and format.id not in {b"ar", b"wad"}:
                expected |= 4
            assert query_capabilities(writer_lib, format.id, variant) == (0, expected)
            assert empty_extensions(writer_lib, format.id) == EMPTY_HINTS.get(format.id.decode(), "").encode()
    for format_id, variant in [(None, None), (b"", None), (b"missing", None), (b"zip", b"missing")]:
        assert query_capabilities(writer_lib, format_id, variant) == (1, 0)
    assert writer_lib.peare_writer_get_create_capabilities(b"zip", None, None) == 1
    assert empty_extensions(writer_lib, None) == empty_extensions(writer_lib, b"unknown") == b""

@pytest.mark.parametrize("format_id", EMPTY_FORMATS)
def test_empty_creation_all_variants_and_filesystems(writer_lib, peare_lib, tmp_path, format_id):
    identifier = format_id.encode()
    descriptors = {value.id: value for value in creation_formats(writer_lib)}
    extension = descriptors[identifier].extension.decode()
    seven_zip = _seven_zip_executable()
    tar = _external_tool("bsdtar.exe", "bsdtar", "tar.exe", "tar")
    for variant in creation_variants(writer_lib, identifier):
        for filesystem in filesystems(writer_lib, identifier):
            case = tmp_path / (variant.decode() + "-" + (filesystem or b"default").decode())
            case.mkdir()
            output = case / ("empty." + extension)
            create_empty(writer_lib, output, identifier, variant, filesystem)
            assert output.is_file() and output.stat().st_size > 0
            opened = peare_lib.open_file(str(output))
            assert opened is not None, (format_id, variant, filesystem, peare_lib.last_open_status)
            with opened:
                count = C.c_size_t()
                assert opened._L.peare_opener_get_folder_count(opened._h, C.byref(count)) == 0
                for index in range(count.value):
                    resources = C.c_size_t()
                    assert opened._L.peare_opener_get_resource_count(opened._h, index, C.byref(resources)) == 0
            if format_id == "zip":
                with zipfile.ZipFile(output) as archive:
                    assert archive.namelist() == []
            elif format_id == "wad":
                signature, lumps = (_quake_wad_lumps(output) if variant in {b"wad2", b"wad3"} else _wad_lumps(output))
                assert signature in {b"IWAD", b"PWAD", b"WAD2", b"WAD3"} and not lumps
            elif format_id == "rpm":
                check_rpm_payload(output, variant, {})
            elif format_id == "vhdx" and os.name == "nt":
                _assert_windows_vhdx_oracle(output, 4096 if b"4kn" in variant else 512)
            elif format_id == "cpio" and tar:
                checked = subprocess.run([tar, "-tf", str(output)], capture_output=True, timeout=60, check=False)
                assert checked.returncode == 0 and not checked.stdout.strip(), (variant, checked.stderr)
            elif format_id == "tar-zstd":
                import zstandard
                with zstandard.ZstdDecompressor().stream_reader(output.open("rb")) as stream:
                    payload = stream.read()
                with tarfile.open(fileobj=io.BytesIO(payload), mode="r:") as archive:
                    assert archive.getnames() == []
            elif format_id in {"raw-disk", "vhd", "vmdk"} and check_empty_disk_filesystem(
                    writer_lib, output, format_id, variant, filesystem):
                pass
            elif seven_zip and format_id not in {"vdi", "vhdx", "tar-zstd"}:
                forced = ["-tMBR" if variant == b"mbr" else "-tGPT"] if format_id == "raw-disk" else (
                    ["-tVHD"] if format_id == "vhd" else ["-tVMDK"] if format_id == "vmdk" else [])
                checked = subprocess.run([seven_zip, "t", *forced, str(output)], capture_output=True, timeout=60, check=False)
                assert checked.returncode == 0, (format_id, variant, filesystem, checked.stdout, checked.stderr)
            shutil.rmtree(case)

@pytest.mark.parametrize("format_id", INPUT_REQUIRED)
def test_zero_input_stream_requests_preserve_destinations(writer_lib, tmp_path, format_id):
    variant = next(creation_variants(writer_lib, format_id.encode()))
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        for exists in [False, True]:
            output = tmp_path / ("existing" if exists else "new")
            if exists:
                shutil.copy2(SEED, output)
            original = output.read_bytes() if exists else None
            options = _WriterCreateOptions(format_id.encode(), variant, None)
            assert writer_lib.peare_writer_add_files_to_ex(writer, str(output).encode(), C.byref(options), 0, None, 0) == 10
            assert (output.read_bytes() == original) if exists else not output.exists()
    finally:
        writer_lib.peare_writer_destroy(writer)

def test_zero_input_update_and_invalid_pointer_do_not_change_source(writer_lib, tmp_path):
    output = tmp_path / "source.7z"
    shutil.copy2(SEED, output)
    before = output.read_bytes()
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        assert writer_lib.peare_writer_add_files_to_ex(writer, str(output).encode(), None, 0, None, 0) == 1
        options = _WriterCreateOptions(b"zip", b"store", None)
        assert writer_lib.peare_writer_add_files_to_ex(writer, str(output).encode(), C.byref(options), 0, None, 1) == 1
        assert output.read_bytes() == before
    finally:
        writer_lib.peare_writer_destroy(writer)

@pytest.mark.parametrize("filesystem", [b"ntfs", b"ext2", b"ext3", b"ext4"])
def test_empty_new_filesystem_replaces_destination_but_noop_update_preserves_it(writer_lib, peare_lib, tmp_path, filesystem):
    output = tmp_path / "existing.img"
    shutil.copy2(SEED, output)
    original = hashlib.sha256(SEED.read_bytes()).digest()
    create_empty(writer_lib, output, b"raw-disk", b"mbr", filesystem)
    created_hash = hashlib.sha256(output.read_bytes()).digest()
    assert created_hash != original
    with peare_lib.open_file(str(output)) as opened:
        assert opened is not None
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        assert writer_lib.peare_writer_update_begin(writer, str(output).encode()) == 0
        assert writer_lib.peare_writer_update_finish(writer) == 0
        assert hashlib.sha256(output.read_bytes()).digest() == created_hash
        options = _WriterCreateOptions(b"raw-disk", b"mbr", b"invalid-filesystem")
        assert writer_lib.peare_writer_add_files_to_ex(writer, str(output).encode(), C.byref(options), 0, None, 0) != 0
        assert hashlib.sha256(output.read_bytes()).digest() == created_hash
    finally:
        writer_lib.peare_writer_destroy(writer)
    assert hashlib.sha256(SEED.read_bytes()).digest() == original

def test_empty_tar_requires_its_name_hint_before_writing(writer_lib, peare_gui_path, tmp_path):
    output = tmp_path / "wrong.payload"
    shutil.copy2(SEED, output)
    before = output.read_bytes()
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        options = _WriterCreateOptions(b"tar", b"ustar", None)
        assert writer_lib.peare_writer_add_files_to_ex(writer, str(output).encode(), C.byref(options), 0, None, 0) == 1
    finally:
        writer_lib.peare_writer_destroy(writer)
    report = run_creation(peare_gui_path, tmp_path, {"format": "tar", "destination": str(output), "create": True})
    assert not report["final"]["valid"] and ".tar" in report["final"]["status"]
    assert report["source_unchanged"] and not report["uses_worker"] and output.read_bytes() == before

@pytest.mark.parametrize("format_id", ["tar", "tar-gzip", "tar-bzip2", "tar-zstd", "tar-unix-compress", "tar-xz", "tar-lzma"])
def test_empty_tar_variants_aliases_and_complete_cud(writer_lib, peare_lib, tmp_path, format_id):
    hints = EMPTY_HINTS.get(format_id, ".tgz").split(";")
    payload = tmp_path / "source.txt"
    payload.write_bytes(b"new TAR member\n")
    replacement = tmp_path / "replacement.txt"
    replacement.write_bytes(b"replacement TAR member\n")
    seven_zip = _seven_zip_executable()
    for variant in creation_variants(writer_lib, format_id.encode()):
        for extension in hints:
            output = tmp_path / (variant.decode() + extension)
            create_empty(writer_lib, output, format_id.encode(), variant, None)
            writer = _HANDLE()
            assert writer_lib.peare_writer_create(C.byref(writer)) == 0
            try:
                assert writer_lib.peare_writer_can_add_files(str(output).encode()) == 1, (format_id, variant, extension)
                status = writer_lib.peare_writer_update_begin(writer, str(output).encode())
                assert status == 0, (format_id, variant, extension, writer_lib.peare_writer_last_error(writer))
                assert writer_lib.peare_writer_create_directory(writer, b"DIR") == 0
                assert writer_lib.peare_writer_create_file(writer, str(payload).encode(), b"DIR/FILE") == 0
                assert writer_lib.peare_writer_create_empty_file(writer, b"EMPTY") == 0
                assert writer_lib.peare_writer_rename_entry(writer, b"DIR/FILE", b"DIR/NEXT") == 0
                assert writer_lib.peare_writer_replace_file(writer, str(replacement).encode(), b"DIR/NEXT") == 0
                assert writer_lib.peare_writer_update_finish(writer) == 0, writer_lib.peare_writer_last_error(writer)
                decoded = decoded_tar_payload(output, format_id, seven_zip)
                if decoded is not None:
                    with tarfile.open(fileobj=io.BytesIO(decoded), mode="r:") as archive:
                        assert archive.extractfile("DIR/NEXT").read() == replacement.read_bytes()
                        assert archive.extractfile("EMPTY").read() == b""
                with peare_lib.open_file(str(output)) as opened:
                    assert any(row["sha256"] == hashlib.sha256(replacement.read_bytes()).hexdigest()
                               for row in opened.normalized_tree())
                assert writer_lib.peare_writer_update_begin(writer, str(output).encode()) == 0
                assert writer_lib.peare_writer_delete_entry(writer, b"EMPTY", 0) == 0
                assert writer_lib.peare_writer_delete_entry(writer, b"DIR", 1) == 0
                assert writer_lib.peare_writer_update_finish(writer) == 0
            finally:
                writer_lib.peare_writer_destroy(writer)
            decoded = decoded_tar_payload(output, format_id, seven_zip)
            if decoded is not None:
                with tarfile.open(fileobj=io.BytesIO(decoded), mode="r:") as archive:
                    assert archive.getnames() == []
            assert writer_lib.peare_writer_can_add_files(str(output).encode()) == 1
            output.unlink()

@pytest.mark.parametrize("format_id", ["gzip", "bzip2", "zstd", "xz", "unix-compress", "lzma"])
def test_compressed_zero_payload_without_tar_hint_stays_a_stream(writer_lib, tmp_path, format_id):
    payload = tmp_path / "zeros.bin"
    payload.write_bytes(bytes(1024))
    extension = {value.id.decode(): value.extension.decode() for value in creation_formats(writer_lib)}[format_id]
    output = tmp_path / ("stream." + extension)
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        variant = next(creation_variants(writer_lib, format_id.encode()))
        assert writer_lib.peare_writer_create_begin_variant(writer, format_id.encode(), variant, str(output).encode()) == 0
        assert writer_lib.peare_writer_create_file(writer, str(payload).encode(), b"zeros.bin") == 0
        assert writer_lib.peare_writer_finish(writer) == 0
        before = output.read_bytes()
        assert writer_lib.peare_writer_can_add_files(str(output).encode()) == 0
        assert output.read_bytes() == before
    finally:
        writer_lib.peare_writer_destroy(writer)

@pytest.mark.parametrize("format_id", ["deb", "rpm"])
def test_empty_package_all_variants_complete_cud(writer_lib, peare_lib, tmp_path, format_id):
    payload = tmp_path / "source.txt"
    payload.write_bytes(b"new package member\n")
    replacement = tmp_path / "replacement.txt"
    replacement.write_bytes(b"replacement package member\n")
    for variant in creation_variants(writer_lib, format_id.encode()):
        output = tmp_path / (variant.decode() + "." + format_id)
        create_empty(writer_lib, output, format_id.encode(), variant, None)
        control = None
        if format_id == "deb":
            members = _ar_members(output)
            control = {name: data for name, data in members.items() if not name.startswith("data.tar")}
        writer = _HANDLE()
        assert writer_lib.peare_writer_create(C.byref(writer)) == 0
        try:
            status = writer_lib.peare_writer_update_begin(writer, str(output).encode())
            assert status == 0, (format_id, variant, writer_lib.peare_writer_last_error(writer))
            assert writer_lib.peare_writer_create_directory(writer, b"DIR") == 0
            assert writer_lib.peare_writer_create_file(writer, str(payload).encode(), b"DIR/FILE") == 0
            assert writer_lib.peare_writer_create_empty_file(writer, b"EMPTY") == 0
            assert writer_lib.peare_writer_rename_entry(writer, b"DIR/FILE", b"DIR/NEXT") == 0
            assert writer_lib.peare_writer_replace_file(writer, str(replacement).encode(), b"DIR/NEXT") == 0
            assert writer_lib.peare_writer_update_finish(writer) == 0, writer_lib.peare_writer_last_error(writer)
            expected = {"DIR/NEXT": replacement.read_bytes(), "EMPTY": b""}
            if format_id == "deb":
                members = _ar_members(output)
                assert {name: data for name, data in members.items() if not name.startswith("data.tar")} == control
                data = next(data for name, data in members.items() if name.startswith("data.tar"))
                assert _tar_members(_deb_tar_payload(data, variant.decode().split("+data-")[1])) == expected
            else:
                check_rpm_payload(output, variant, dict(expected, DIR=b""))
            with peare_lib.open_file(str(output)) as opened:
                assert any(row["sha256"] == hashlib.sha256(replacement.read_bytes()).hexdigest()
                           for row in opened.normalized_tree())
            assert writer_lib.peare_writer_update_begin(writer, str(output).encode()) == 0
            assert writer_lib.peare_writer_delete_entry(writer, b"EMPTY", 0) == 0
            assert writer_lib.peare_writer_delete_entry(writer, b"DIR", 1) == 0
            assert writer_lib.peare_writer_update_finish(writer) == 0
            assert writer_lib.peare_writer_update_begin(writer, str(output).encode()) == 0
            assert writer_lib.peare_writer_create_file(writer, str(payload).encode(), b"AGAIN") == 0
            assert writer_lib.peare_writer_update_finish(writer) == 0
        finally:
            writer_lib.peare_writer_destroy(writer)
        expected = {"AGAIN": payload.read_bytes()}
        if format_id == "deb":
            members = _ar_members(output)
            assert {name: data for name, data in members.items() if not name.startswith("data.tar")} == control
            data = next(data for name, data in members.items() if name.startswith("data.tar"))
            assert _tar_members(_deb_tar_payload(data, variant.decode().split("+data-")[1])) == expected
        else:
            check_rpm_payload(output, variant, expected)
        output.unlink()

@pytest.mark.parametrize("format_id", list(EMPTY_HINTS))
def test_gui_empty_output_aliases_and_required_names(peare_gui_path, tmp_path, format_id):
    allowed = [str(tmp_path / ("archive" + extension)) for extension in EMPTY_HINTS[format_id].split(";")]
    upper_name = str(tmp_path / ("archive" + EMPTY_HINTS[format_id].split(";")[-1].upper()))
    targets = [str(tmp_path / "wrong.custom"), *allowed, upper_name]
    report = run_creation(peare_gui_path, tmp_path, {
        "format": format_id, "destination": allowed[0], "targets": targets, "dialog_width": 520,
    }, scale="1.5")
    assert [row["valid"] for row in report["targets"]] == [False] + [True] * (len(targets) - 1)
    assert report["targets"][0]["invalid_kept_open"]
    assert report["final"]["valid"] and report["source_unchanged"]

@pytest.mark.parametrize("view", ["tree", "details"])
@pytest.mark.parametrize("format_id", ["deb", "rpm"])
def test_gui_empty_package_all_variants_complete_cud_persistent(writer_lib, peare_gui_path, tmp_path, format_id, view):
    source = tmp_path / "source.txt"
    source.write_bytes(b"GUI empty package addition\n")
    replacement = tmp_path / "replacement.txt"
    replacement.write_bytes(b"GUI empty package replacement\n")
    operations = []
    outputs = {}
    suffixes = {"raw": "", "gzip": ".gz", "xz": ".xz", "zstd": ".zst", "bzip2": ".bz2", "lzma": ".lzma"}
    for identifier in creation_variants(writer_lib, format_id.encode()):
        variant = identifier.decode()
        destination = tmp_path / (variant + "." + format_id)
        outputs[variant] = destination
        prefix = ""
        if format_id == "deb":
            codec = variant.split("+data-")[1]
            prefix = "data.tar" + suffixes[codec] + "/" + ("data.tar/" if codec != "raw" else "")
        operations.extend([
            {"type": "create_container", "test_id": "create-" + variant,
             "format": format_id, "variant": variant, "destination": str(destination), "sources": []},
            {"type": "create_directory", "name": "GUI", "expect_present": prefix + "GUI"},
            {"type": "add_files", "sources": [str(source)], "destination": "GUI",
             "expect_present": prefix + "GUI/source.txt"},
            {"type": "create_file", "parent": prefix + "GUI", "name": "empty.txt",
             "expect_present": prefix + "GUI/empty.txt"},
            {"type": "rename", "path": prefix + "GUI/source.txt", "name": "renamed.txt",
             "expect_present": prefix + "GUI/renamed.txt", "expect_absent": prefix + "GUI/source.txt"},
            {"type": "replace", "path": prefix + "GUI/renamed.txt", "source": str(replacement),
             "expect_present": prefix + "GUI/renamed.txt"},
            {"type": "delete", "path": prefix + "GUI/empty.txt", "expect_absent": prefix + "GUI/empty.txt"},
            {"type": "delete", "path": prefix + "GUI", "expect_absent": prefix + "GUI"},
            {"type": "add_files", "sources": [str(source)], "destination": "",
             "expect_present": prefix + "source.txt"},
        ])
    scenario = tmp_path / "matrix.json"
    scenario.write_text(json.dumps({"view": view, "operations": operations}), encoding="utf-8")
    output = tmp_path / "gui"
    runner = ROOT / "tests/run_gui_writer_tests.py"
    result = subprocess.run([sys.executable, str(runner), "--exe", str(peare_gui_path),
                             "--image", str(SEED), "--scenario", str(scenario),
                             "--output-dir", str(output), "--timeout", "900"],
                            capture_output=True, text=True, timeout=920, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads((output / "writer-test-report.json").read_text(encoding="utf-8"))
    assert report["stage"] == "complete" and len(report["operations"]) == len(operations)
    assert all(row["passed"] for row in report["operations"])
    memory = json.loads((output / "writer-test-memory.json").read_text(encoding="utf-8"))
    assert len(memory["samples"]) >= 2 and memory["peak"]
    expected = {source.name: source.read_bytes()}
    for variant, destination in outputs.items():
        if format_id == "deb":
            members = _ar_members(destination)
            data = next(data for name, data in members.items() if name.startswith("data.tar"))
            assert _tar_members(_deb_tar_payload(data, variant.split("+data-")[1])) == expected
        else:
            check_rpm_payload(destination, variant.encode(), expected)

@pytest.mark.parametrize("format_id", list(EMPTY_HINTS))
def test_empty_output_wrong_name_preserves_existing_destination(writer_lib, tmp_path, format_id):
    output = tmp_path / "wrong.custom"
    shutil.copy2(SEED, output)
    before = output.read_bytes()
    writer = _HANDLE()
    assert writer_lib.peare_writer_create(C.byref(writer)) == 0
    try:
        variant = next(creation_variants(writer_lib, format_id.encode()))
        options = _WriterCreateOptions(format_id.encode(), variant, None)
        assert writer_lib.peare_writer_add_files_to_ex(writer, str(output).encode(), C.byref(options), 0, None, 0) == 1
        assert output.read_bytes() == before
    finally:
        writer_lib.peare_writer_destroy(writer)

@pytest.mark.parametrize("format_id", INPUT_REQUIRED)
def test_gui_requires_inputs_for_stream_formats(peare_gui_path, tmp_path, format_id):
    output = tmp_path / "no-output"
    report = run_creation(peare_gui_path, tmp_path, {"format": format_id, "destination": str(output), "create": True})
    assert not report["final"]["valid"] and "input file" in report["final"]["status"]
    assert report["source_unchanged"] and not report["uses_worker"] and not output.exists()

@pytest.mark.parametrize("scale", ["1", "1.5"])
@pytest.mark.parametrize("encrypt", [False, True])
def test_gui_creates_empty_archive_and_retains_password(peare_gui_path, peare_lib, tmp_path, scale, encrypt):
    output = tmp_path / "empty.7z"
    secret = "Empty-archive-test"
    before = hashlib.sha256(SEED.read_bytes()).digest()
    report = run_creation(peare_gui_path, tmp_path, {
        "format": "7z", "variant": "lzma2-1", "destination": str(output), "dialog_width": 520,
        "create": True, "encrypt": encrypt, "password": secret if encrypt else "",
        "confirmation": secret if encrypt else "",
    }, scale=scale)
    assert report["final"]["valid"] and report["final"]["sources"] == 0
    assert "Empty output:" in report["final"]["status"] and not report["error"]
    assert report["uses_worker"] and report["interactive_priority"] and report["gui_heartbeats"] > 0
    with peare_lib.open_file(str(output), password=secret if encrypt else None) as opened:
        assert opened.normalized_tree() == []
    if encrypt:
        rejected = peare_lib.open_file(str(output), password="wrong")
        if rejected is not None:
            rejected.close()
        assert rejected is None
    assert hashlib.sha256(SEED.read_bytes()).digest() == before

@pytest.mark.xdist_group("high-memory")
def test_gui_empty_creation_all_variants_persistent(
        writer_lib, peare_gui_path, tmp_path, gui_cud_exclusive_lock):
    operations = []
    for format in creation_formats(writer_lib):
        if format.id.decode() not in EMPTY_FORMATS:
            continue
        for variant in creation_variants(writer_lib, format.id):
            for filesystem in filesystems(writer_lib, format.id):
                output = tmp_path / (f"empty-{len(operations)}." + format.extension.decode())
                operation = {"type": "create_container", "format": format.id.decode(), "variant": variant.decode(),
                             "sources": [], "destination": str(output), "cleanup_created_container": True,
                             "test_id": "/".join([format.id.decode(), variant.decode(), (filesystem or b"default").decode()])}
                if filesystem:
                    operation["filesystem"] = filesystem.decode()
                operations.append(operation)
    scenario = tmp_path / "matrix.json"
    scenario.write_text(json.dumps({"view": "tree", "operations": operations}), encoding="utf-8")
    output_dir = tmp_path / "gui"
    result = subprocess.run([sys.executable, str(ROOT / "tests/run_gui_writer_tests.py"), "--exe", str(peare_gui_path),
                             "--image", str(SEED), "--scenario", str(scenario), "--output-dir", str(output_dir), "--timeout", "1500"],
                            capture_output=True, text=True, timeout=1520, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads((output_dir / "writer-test-report.json").read_text(encoding="utf-8"))
    assert report["stage"] == "complete" and len(report["operations"]) == len(operations)
    assert all(row["passed"] for row in report["operations"])
    memory = json.loads((output_dir / "writer-test-memory.json").read_text(encoding="utf-8"))
    assert len(memory["samples"]) >= 2 and memory["peak"]
    assert not list(tmp_path.glob("empty-*.*"))

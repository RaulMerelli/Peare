"""Validate authentic Veeam VBK samples through the public Opener ABI."""

import ctypes as C
import hashlib
import json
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


def _vbr13_report_paths(root):
    provenance = root.parent / "ground_truth"
    return (provenance / "veeam_restore.json",
            lambda run: provenance / f"state{run}" / "files.json")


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


def test_veeam_vbk_chain_rejects_repeated_full_backups(peare_lib):
    sample_dir = os.environ.get("PEARE_VBK_SAMPLE_DIR")
    if not sample_dir:
        pytest.skip("Set PEARE_VBK_SAMPLE_DIR to the local authentic VBK samples")
    sample = Path(sample_dir) / "test9.vbk"
    if not sample.is_file():
        pytest.skip(f"Local VBK sample is unavailable: {sample}")

    from test_callback_source_abi import CallbackSource, _open_parts

    sources = [
        CallbackSource(peare_lib, sample, name="first.bin"),
        CallbackSource(peare_lib, sample, name="second.bin"),
    ]
    try:
        status, opener = _open_parts(peare_lib, sources)
        if opener is not None:
            opener.close()
        assert status != 0 and opener is None
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_veeam_full_manifest_matches_standalone(peare_lib):
    sample_dir = os.environ.get("PEARE_VEEAM_FULL_MANIFEST_DIR")
    if not sample_dir:
        pytest.skip("Set PEARE_VEEAM_FULL_MANIFEST_DIR to a VBK/VBM pair")
    root = Path(sample_dir)
    storage = list(root.glob("*.vbk"))
    manifests = list(root.glob("*.vbm"))
    assert len(storage) == len(manifests) == 1

    from test_callback_source_abi import CallbackSource, _open_parts

    direct = peare_lib.open_file(str(storage[0]))
    assert direct is not None
    sources = [CallbackSource(peare_lib, path, name=path.name)
               for path in storage + manifests]
    opener = None
    try:
        status, opener = _open_parts(peare_lib, sources)
        assert status == 0 and opener is not None
        assert opener.container_format() == "VEEAM_VBK"
        with direct:
            direct_tree = direct.normalized_tree(recurse_containers=False)
        assert opener.normalized_tree(recurse_containers=False) == direct_tree
    finally:
        if opener is not None:
            opener.close()
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def _hash_vbk_resources(peare_lib, opener):
    from peare_opener import _Context, _HANDLE

    result = {}
    for folder in range(opener.folder_count()):
        folder_path = opener.folder_type(folder)
        folder_parts = folder_path.split("\x1f") if folder_path else []
        for index in range(opener.resource_count(folder)):
            resource = _HANDLE()
            status = opener._L.peare_opener_open_resource_at(
                opener._h, folder, index, C.byref(resource)
            )
            assert status == 0
            try:
                context = _Context()
                status = opener._L.peare_resource_get_context(
                    resource, C.byref(context)
                )
                assert status == 0
                name = context.identifier_utf8.to_bytes().decode("utf-8", "replace")
                resource_type = context.type_utf8.to_bytes().decode("utf-8", "replace")
                size = int(context.data_size)
                is_container = bool(context.is_container)
                opener._L.peare_resource_context_free(C.byref(context))
                if is_container:
                    continue

                path_parts = list(folder_parts)
                if path_parts and path_parts[-1] == resource_type:
                    path_parts.pop()
                path_parts.append(name)
                path = "/".join(path_parts)
                assert path not in result
                digest = hashlib.sha256()
                offset = 0
                while offset < size:
                    chunk = peare_lib.read_resource(
                        resource, offset, min(1024 * 1024, size - offset)
                    )
                    assert chunk
                    digest.update(chunk)
                    offset += len(chunk)
                result[path] = (size, digest.hexdigest())
            finally:
                opener._L.peare_resource_destroy(resource)
    return result


@pytest.mark.parametrize("kind,variable", [
    ("vib", "PEARE_VEEAM_FORWARD_CHAIN_DIR"),
    ("vrb", "PEARE_VEEAM_REVERSE_CHAIN_DIR"),
])
def test_veeam_incremental_chain_matches_independent_restore(peare_lib, kind, variable):
    chain_dir = os.environ.get(variable) or os.environ.get("PEARE_VEEAM_CHAIN_DIR")
    if not chain_dir:
        pytest.skip(f"Set {variable} to an authentic Veeam chain fixture")
    root = Path(chain_dir)
    manifests = sorted(root.glob("*.vbm"))
    storage = sorted(path for path in root.iterdir()
                     if path.suffix.lower() in {".vbk", ".vib", ".vrb"})
    increments = [path for path in storage if path.suffix.lower() != ".vbk"]
    if not os.environ.get(variable) and increments and increments[0].suffix.lower() != f".{kind}":
        pytest.skip(f"The legacy chain fixture is not a {kind} chain")
    expected_path = root / "expected.json"
    assert manifests and storage and expected_path.is_file(), "Incomplete Veeam chain fixture"
    assert len(manifests) == 1
    assert len(storage) == len(increments) + 1 and len(increments) >= 1
    assert all(path.suffix.lower() == f".{kind}" for path in increments)
    expected = json.loads(expected_path.read_text(encoding="utf-8"))
    independent_reader = expected.get("independent_reader")
    restore_point = expected.get("restore_point")
    point_number = expected.get("point_number")
    members = expected.get("members")
    assert isinstance(independent_reader, str) and independent_reader.strip()
    assert isinstance(restore_point, str) and restore_point.strip()
    assert type(point_number) is int and point_number > 0
    if kind == "vrb":
        import xml.etree.ElementTree as ET
        points = ET.parse(manifests[0]).findall(".//Point")
        raw_numbers = sorted({float(point.attrib["Num"]) for point in points})
        numbers = (list(range(1, len(raw_numbers) + 1))
                   if any(n == 0 or not n.is_integer() for n in raw_numbers)
                   else [int(n) for n in raw_numbers])
        assert point_number in numbers and point_number < max(numbers), "VRB test must select a historical point"
    assert isinstance(members, dict) and members
    expected_members = {}
    for path, record in members.items():
        assert isinstance(path, str) and path
        assert isinstance(record, dict)
        size = record.get("size")
        digest = record.get("sha256")
        assert type(size) is int and size >= 0
        assert isinstance(digest, str) and len(digest) == 64
        int(digest, 16)
        normalized_path = path.replace("\\", "/")
        assert normalized_path not in expected_members
        expected_members[normalized_path] = (size, digest.lower())

    from test_callback_source_abi import CallbackSource, _open_parts

    paths = storage + manifests
    sources = [CallbackSource(peare_lib, path, mode="bulk", name=path.name) for path in paths]
    opener = None
    try:
        # A manifest, not caller order, determines the chain.
        status, opener = _open_parts(peare_lib, list(reversed(sources)),
                                     veeam_restore_point=point_number)
        assert status == 0 and opener is not None
        assert opener.container_format() == "VEEAM_VBK"
        actual_members = _hash_vbk_resources(peare_lib, opener)
        assert actual_members == expected_members
    finally:
        if opener is not None:
            opener.close()
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_veeam_vbk_rejects_short_header(peare_lib, tmp_path):
    malformed = tmp_path / "short-header.bin"
    malformed.write_bytes(b"\0" * 32)
    assert peare_lib.open_file(str(malformed)) is None


def _veeam_child(lib, opener, resource):
    from peare_opener import _HANDLE

    source = _HANDLE()
    assert opener._L.peare_resource_get_source(resource, C.byref(source)) == 0
    try:
        child = lib._open_source(source)
        assert child is not None, "Cannot open nested Veeam disk resource"
        return child
    finally:
        opener._L.peare_source_destroy(source)


def _veeam_resources(opener):
    from peare_opener import _Context, _HANDLE

    for folder in range(opener.folder_count()):
        for index in range(opener.resource_count(folder)):
            resource = _HANDLE()
            assert opener._L.peare_opener_open_resource_at(
                opener._h, folder, index, C.byref(resource)
            ) == 0
            try:
                context = _Context()
                assert opener._L.peare_resource_get_context(resource, C.byref(context)) == 0
                try:
                    name = context.identifier_utf8.to_bytes().decode("utf-8")
                    size = int(context.data_size)
                finally:
                    opener._L.peare_resource_context_free(C.byref(context))
                yield name, size, resource
            finally:
                opener._L.peare_resource_destroy(resource)


def _veeam_files(lib, opener, expected, prefix=""):
    actual = {}
    for name, size, resource in _veeam_resources(opener):
        path = (prefix + name).casefold()
        if name.casefold() == "system volume information":
            continue
        assert path in expected, f"Unexpected restored path: {path}"
        assert path not in actual
        if expected[path]["type"] == "dir":
            actual[path] = ("dir",)
            with _veeam_child(lib, opener, resource) as child:
                actual.update(_veeam_files(lib, child, expected, path + "/"))
        else:
            digest = hashlib.sha256()
            offset = 0
            while offset < size:
                chunk = lib.read_resource(resource, offset, min(1024 * 1024, size - offset))
                assert chunk, path
                digest.update(chunk)
                offset += len(chunk)
            actual[path] = ("file", size, digest.hexdigest())
    return actual


def test_veeam_reverse_restore_points_against_ground_truth(peare_lib):
    fixture = os.environ.get("PEARE_VEEAM_REVERSE_GROUND_TRUTH_DIR")
    if not fixture:
        pytest.skip("Set PEARE_VEEAM_REVERSE_GROUND_TRUTH_DIR to the external reverse fixture")
    root = Path(fixture)
    provenance = root / "provenance"
    reports = json.loads((provenance / "ground_truth_veeam_restore.json").read_text(encoding="utf-8"))
    restores = {r["run"]: r for r in reports if r["scenario"] == "chain_default"
                and r["method"] == "Start-VBRRestoreVMFiles" and r["run"] in (1, 2)}
    assert set(restores) == {1, 2}
    paths = sorted(p for p in root.iterdir() if p.suffix.lower() in {".vbk", ".vrb", ".vbm"})
    assert sorted(p.suffix.lower() for p in paths) == [".vbk", ".vbm", ".vrb"]
    from test_callback_source_abi import CallbackSource, _find_resource, _open_parts

    sources = [CallbackSource(peare_lib, p, mode="bulk", name=p.name) for p in paths]
    try:
        for point, restore in restores.items():
            status, opener = _open_parts(peare_lib, list(reversed(sources)), veeam_restore_point=point)
            assert status == 0 and opener is not None
            with opener:
                expected_names = {r["name"] for r in restore["restored"]}
                names = {name for name, _, _ in _veeam_resources(opener)
                         if name != "summary.xml" and not name.startswith("FsAwareMeta:")}
                assert names == expected_names
                disks = json.loads((provenance / f"ground_truth_state{point}_files.json")
                                   .read_text(encoding="utf-8"))["disks"]
                for record in restore["restored"]:
                    resource, size = _find_resource(opener, record["name"])
                    try:
                        if record["name"].endswith(".vhdx"):
                            assert size == record["virtual_size"]
                            disk = next(d for d in disks if d["key"] == Path(record["name"]).stem)
                            entries = {e["path"].casefold(): e for e in disk["entries"]}
                            with _veeam_child(peare_lib, opener, resource) as disk_opener:
                                for index, (_, _, partition) in enumerate(_veeam_resources(disk_opener)):
                                    if index == (1 if disk["partition_style"] == "GPT" else 0):
                                        with _veeam_child(peare_lib, disk_opener, partition) as fs:
                                            actual = _veeam_files(peare_lib, fs, entries)
                                        break
                                else:
                                    pytest.fail("Expected disk partition is missing")
                            wanted = {p: (("dir",) if e["type"] == "dir" else
                                          ("file", e["size"], e["sha256"]))
                                      for p, e in entries.items()}
                            assert actual == wanted
                        else:
                            assert size == record["size"]
                            data = peare_lib.read_resource(resource, 0, size) if size else b""
                            assert hashlib.sha256(data).hexdigest() == record["sha256"]
                    finally:
                        opener._L.peare_resource_destroy(resource)
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_veeam_vbr13_forward_restore_points(peare_lib):
    fixture = os.environ.get("PEARE_VEEAM_VBR13_FIXTURE_DIR")
    if not fixture:
        pytest.skip("Set PEARE_VEEAM_VBR13_FIXTURE_DIR to the external VBR 13 fixture")
    root = Path(fixture)
    report_path, state_path = _vbr13_report_paths(root)
    restores = json.loads(report_path.read_text(encoding="utf-8"))
    restores = [r for r in restores if r["scenario"] == "chain_default"
                and r["method"] == "Start-VBRRestoreVMFiles"]
    assert [r["run"] for r in restores] == [1, 2, 3]
    parts = sorted(p for p in root.iterdir() if p.suffix.lower() in {".vbk", ".vib"})
    manifests = list(root.glob("*.vbm"))
    assert [p.suffix.lower() for p in parts] == [".vbk", ".vib", ".vib"]
    assert len(manifests) == 1

    from test_callback_source_abi import CallbackSource, _find_resource, _open_parts

    invalid_sources = [CallbackSource(peare_lib, p, mode="bulk", name=p.name)
                       for p in parts + manifests]
    try:
        status, opener = _open_parts(peare_lib, invalid_sources, veeam_restore_point=999999)
        assert status != 0 and opener is None
    finally:
        for source in invalid_sources:
            peare_lib._lib.peare_source_destroy(source.handle)

    for restore in restores:
        run = restore["run"]
        paths = parts + manifests
        sources = [CallbackSource(peare_lib, p, mode="bulk", name=p.name) for p in paths]
        opener = None
        try:
            status, opener = _open_parts(peare_lib, list(reversed(sources)),
                                        veeam_restore_point=run)
            assert status == 0 and opener is not None
            names = [name for name, _, _ in _veeam_resources(opener)]
            expected_configs = {r["name"] for r in restore["restored"]
                                if r["name"].endswith((".vmcx", ".vmgs", ".vmrs"))}
            assert {name for name in names if name.endswith((".vmcx", ".vmgs", ".vmrs"))} == expected_configs
            for record in restore["restored"]:
                name = record["name"]
                resource, size = _find_resource(opener, name)
                try:
                    if name.endswith(".vhdx"):
                        assert size == record["virtual_size"]
                        disk_key = name.removesuffix(".vhdx")
                        truth = json.loads(state_path(run).read_text(encoding="utf-8"))
                        disk = next(d for d in truth["disks"] if d["key"] == disk_key)
                        expected = {e["path"].casefold(): e for e in disk["entries"]}
                        partition_index = 1 if disk["partition_style"] == "GPT" else 0
                        with _veeam_child(peare_lib, opener, resource) as disk_opener:
                            actual = None
                            for index, (_, _, partition) in enumerate(_veeam_resources(disk_opener)):
                                if index == partition_index:
                                    with _veeam_child(peare_lib, disk_opener, partition) as fs:
                                        actual = _veeam_files(peare_lib, fs, expected)
                                    break
                            assert actual is not None
                        wanted = {p: (("dir",) if e["type"] == "dir" else
                                      ("file", e["size"], e["sha256"]))
                                  for p, e in expected.items()}
                        assert actual == wanted
                    else:
                        assert size == record["size"]
                        data = peare_lib.read_resource(resource, 0, size) if size else b""
                        assert hashlib.sha256(data).hexdigest() == record["sha256"]
                finally:
                    opener._L.peare_resource_destroy(resource)
        finally:
            if opener is not None:
                opener.close()
            for source in sources:
                peare_lib._lib.peare_source_destroy(source.handle)


def test_veeam_vbr13_active_full_historical_points(peare_lib):
    suite = os.environ.get("PEARE_VEEAM_VBR13_SUITE_DIR")
    fixture = os.environ.get("PEARE_VEEAM_VBR13_FIXTURE_DIR")
    if not suite or not fixture:
        pytest.skip("Set VBR 13 suite and fixture directories to run the variant tests")
    root = Path(suite) / "chain_active_full"
    report_path, _ = _vbr13_report_paths(Path(fixture))
    reports = json.loads(report_path.read_text(encoding="utf-8"))
    restores = [r for r in reports if r["scenario"] == "chain_active_full"
                and r["method"] == "Start-VBRRestoreVMFiles"]
    assert [r["run"] for r in restores] == [1, 2, 3]
    from test_callback_source_abi import CallbackSource, _find_resource, _open_parts

    paths = sorted(p for p in root.iterdir() if p.suffix.lower() in {".vbk", ".vib", ".vbm"})
    sources = [CallbackSource(peare_lib, p, mode="bulk", name=p.name) for p in paths]
    try:
        for restore in restores:
            status, opener = _open_parts(peare_lib, sources, veeam_restore_point=restore["run"])
            assert status == 0 and opener is not None
            try:
                for record in restore["restored"]:
                    resource, size = _find_resource(opener, record["name"])
                    try:
                        if not record["name"].endswith(".vhdx"):
                            assert size == record["size"]
                            data = peare_lib.read_resource(resource, 0, size) if size else b""
                            assert hashlib.sha256(data).hexdigest() == record["sha256"]
                    finally:
                        opener._L.peare_resource_destroy(resource)
            finally:
                opener.close()
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


@pytest.mark.parametrize("scenario", [
    "comp_none", "comp_dedupe", "comp_high", "comp_extreme", "dedup_off",
    "block_wan", "block_lan", "block_large", "zip", "chain_active_full",
])
def test_veeam_vbr13_storage_variants(peare_lib, scenario):
    suite = os.environ.get("PEARE_VEEAM_VBR13_SUITE_DIR")
    fixture = os.environ.get("PEARE_VEEAM_VBR13_FIXTURE_DIR")
    if not suite or not fixture:
        pytest.skip("Set VBR 13 suite and fixture directories to run the variant tests")
    root = Path(suite) / scenario
    report_path, state_path = _vbr13_report_paths(Path(fixture))
    reports = json.loads(report_path.read_text(encoding="utf-8"))
    reports = [r for r in reports if r["scenario"] == scenario and
               r["method"] == ("Extract.exe -restore" if scenario == "zip" else "Start-VBRRestoreVMFiles")]
    assert reports and all(r.get("session_result") == "Success" or r.get("exit_code") == 0
                           for r in reports)
    restore = max(reports, key=lambda r: r["run"])
    parts = sorted(p for p in root.iterdir() if p.suffix.lower() in {".vbk", ".vib", ".vrb", ".vbm"})
    assert parts
    from test_callback_source_abi import CallbackSource, _find_resource, _open_parts

    sources = [CallbackSource(peare_lib, p, mode="bulk", name=p.name) for p in parts]
    opener = None
    try:
        status, opener = _open_parts(peare_lib, list(reversed(sources)))
        assert status == 0 and opener is not None
        for record in restore["restored"]:
            name = record["name"].rsplit("/", 1)[-1]
            resource, size = _find_resource(opener, name)
            try:
                if name.endswith(".vhdx"):
                    assert size == record["virtual_size"]
                    truth = json.loads(state_path(restore["run"]).read_text(encoding="utf-8"))
                    disk = next(d for d in truth["disks"] if d["key"] == name.removesuffix(".vhdx"))
                    expected = {e["path"].casefold(): e for e in disk["entries"]}
                    wanted = {p: (("dir",) if e["type"] == "dir" else
                                  ("file", e["size"], e["sha256"])) for p, e in expected.items()}
                    with _veeam_child(peare_lib, opener, resource) as disk_opener:
                        actual = None
                        for index, (_, _, partition) in enumerate(_veeam_resources(disk_opener)):
                            if index == (1 if disk["partition_style"] == "GPT" else 0):
                                with _veeam_child(peare_lib, disk_opener, partition) as fs:
                                    actual = _veeam_files(peare_lib, fs, expected)
                                break
                        assert actual == wanted
                else:
                    assert size == record["size"]
                    data = peare_lib.read_resource(resource, 0, size) if size else b""
                    assert hashlib.sha256(data).hexdigest() == record["sha256"]
            finally:
                opener._L.peare_resource_destroy(resource)
    finally:
        if opener is not None:
            opener.close()
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_veeam_vbr13_missing_forward_parent_is_rejected(peare_lib):
    fixture = os.environ.get("PEARE_VEEAM_VBR13_FIXTURE_DIR")
    if not fixture:
        pytest.skip("Set PEARE_VEEAM_VBR13_FIXTURE_DIR to the external VBR 13 fixture")
    root = Path(fixture)
    full = sorted(root.glob("*.vbk"))
    increments = sorted(root.glob("*.vib"))
    manifests = sorted(root.glob("*.vbm"))
    assert len(full) == len(manifests) == 1 and len(increments) >= 2
    from test_callback_source_abi import CallbackSource, _open_parts

    sources = [CallbackSource(peare_lib, p, mode="bulk", name=p.name)
               for p in full + [increments[-1]] + manifests]
    try:
        status, opener = _open_parts(peare_lib, sources)
        if opener is not None:
            opener.close()
        assert status != 0 and opener is None
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_veeam_vbr13_manifest_rejects_swapped_storage(peare_lib):
    fixture = os.environ.get("PEARE_VEEAM_VBR13_FIXTURE_DIR")
    if not fixture:
        pytest.skip("Set PEARE_VEEAM_VBR13_FIXTURE_DIR to the external VBR 13 fixture")
    root = Path(fixture)
    full = sorted(root.glob("*.vbk"))
    increments = sorted(root.glob("*.vib"))
    manifests = sorted(root.glob("*.vbm"))
    assert len(full) == len(manifests) == 1 and len(increments) >= 2
    from test_callback_source_abi import CallbackSource, _open_parts

    sources = [CallbackSource(peare_lib, path, mode="bulk", name=path.name)
               for path in full + increments[2:] + manifests]
    sources.extend(CallbackSource(peare_lib, path, mode="bulk", name=other.name)
                   for path, other in zip(increments[:2], reversed(increments[:2])))
    try:
        status, opener = _open_parts(peare_lib, sources)
        if opener is not None:
            opener.close()
        assert status != 0 and opener is None
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_veeam_reverse_manifest_rejects_swapped_storage(peare_lib):
    fixture = os.environ.get("PEARE_VEEAM_REVERSE_CHAIN_DIR")
    if not fixture:
        pytest.skip("Set PEARE_VEEAM_REVERSE_CHAIN_DIR to an authentic reverse chain")
    root = Path(fixture)
    full = sorted(root.glob("*.vbk"))
    increments = sorted(root.glob("*.vrb"))
    manifests = sorted(root.glob("*.vbm"))
    assert len(full) == len(manifests) == 1 and increments
    if len(increments) < 2:
        pytest.skip("Two reverse increments are required to test swapped storage")
    from test_callback_source_abi import CallbackSource, _open_parts

    sources = [CallbackSource(peare_lib, path, mode="bulk", name=path.name)
               for path in full + increments[2:] + manifests]
    sources.extend(CallbackSource(peare_lib, path, mode="bulk", name=other.name)
                   for path, other in zip(increments[:2], reversed(increments[:2])))
    try:
        status, opener = _open_parts(peare_lib, sources)
        if opener is not None:
            opener.close()
        assert status != 0 and opener is None
    finally:
        for source in sources:
            peare_lib._lib.peare_source_destroy(source.handle)


def test_veeam_reverse_without_manifest_matches_manifest(peare_lib):
    fixture = os.environ.get("PEARE_VEEAM_REVERSE_CHAIN_DIR")
    if not fixture:
        pytest.skip("Set PEARE_VEEAM_REVERSE_CHAIN_DIR to an authentic reverse chain")
    root = Path(fixture)
    full = sorted(root.glob("*.vbk"))
    increments = sorted(root.glob("*.vrb"))
    manifests = sorted(root.glob("*.vbm"))
    assert len(full) == len(manifests) == 1 and increments
    from test_callback_source_abi import CallbackSource, _open_parts

    def read_chain(paths):
        sources = [CallbackSource(peare_lib, path, mode="bulk", name=path.name) for path in paths]
        opener = None
        try:
            status, opener = _open_parts(peare_lib, sources)
            assert status == 0 and opener is not None
            return _hash_vbk_resources(peare_lib, opener)
        finally:
            if opener is not None:
                opener.close()
            for source in sources:
                peare_lib._lib.peare_source_destroy(source.handle)

    assert read_chain(increments + full) == read_chain(full + increments + manifests)


def test_veeam_vbr13_forward_without_manifest_checks_links(peare_lib):
    fixture = os.environ.get("PEARE_VEEAM_VBR13_FIXTURE_DIR")
    if not fixture:
        pytest.skip("Set PEARE_VEEAM_VBR13_FIXTURE_DIR to the external VBR 13 fixture")
    root = Path(fixture)
    full = sorted(root.glob("*.vbk"))
    increments = sorted(root.glob("*.vib"))
    manifests = sorted(root.glob("*.vbm"))
    assert len(full) == len(manifests) == 1 and len(increments) >= 2

    from test_callback_source_abi import CallbackSource, _find_resource, _open_parts

    retained_sources = []

    def open_chain(paths):
        sources = [CallbackSource(peare_lib, path, mode="bulk", name=path.name) for path in paths]
        retained_sources.extend(sources)
        try:
            return _open_parts(peare_lib, sources)
        finally:
            for source in sources:
                peare_lib._lib.peare_source_destroy(source.handle)

    for paths in (full + increments[1:], full + list(reversed(increments)), increments + full):
        status, opener = open_chain(paths)
        if opener is not None:
            opener.close()
        assert status != 0 and opener is None

    status, reference = open_chain(full + increments + manifests)
    assert status == 0 and reference is not None
    status, actual = open_chain(full + increments)
    assert status == 0 and actual is not None
    try:
        report_path, _ = _vbr13_report_paths(root)
        report = json.loads(report_path.read_text(encoding="utf-8"))
        restore = next(r for r in report if r["scenario"] == "chain_default"
                       and r["method"] == "Start-VBRRestoreVMFiles" and r["run"] == 3)
        for record in restore["restored"]:
            name = record["name"]
            left, left_size = _find_resource(reference, name)
            right, right_size = _find_resource(actual, name)
            try:
                assert left_size == right_size
                for offset in sorted({0, max(0, left_size // 2 - 4096), max(0, left_size - 8192)}):
                    count = min(8192, left_size - offset)
                    if count:
                        assert peare_lib.read_resource(left, offset, count) == \
                            peare_lib.read_resource(right, offset, count)
            finally:
                reference._L.peare_resource_destroy(left)
                actual._L.peare_resource_destroy(right)
    finally:
        reference.close()
        actual.close()

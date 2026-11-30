import hashlib
import json
import subprocess
from pathlib import Path

import pytest

from test_gui_archive_test import _qt_environment
from test_writer import _seven_zip_executable

ROOT = Path(__file__).resolve().parents[1]


def run_search(peare_gui_path, tmp_path, source, searches, *, folder="", scale="1", password="", close_running=False):
    inputs = [source] if source.is_file() else sorted(path for path in source.rglob("*") if path.is_file())
    hashes = {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    scenario = tmp_path / "scenario.json"
    scenario.write_text(json.dumps({"folder": folder, "width": 860, "searches": searches,
                                   "close_running": close_running}), encoding="utf-8")
    report = tmp_path / "report.json"
    environment = _qt_environment(ROOT, peare_gui_path)
    environment["QT_SCALE_FACTOR"] = scale
    environment["PEARE_GUI_TEST_PASSWORD"] = password
    result = subprocess.run(
        [str(peare_gui_path), "--gui-test-search", str(source), str(scenario),
         str(report), str(tmp_path / "search.png")],
        capture_output=True, text=True, env=environment, timeout=120, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    assert {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs} == hashes
    return json.loads(report.read_text(encoding="utf-8"))


def paths(report):
    return sorted(row["path"] for row in report["results"])


@pytest.mark.parametrize("scale", ["1", "1.5"])
def test_search_local_names_content_encodings_and_cancel(peare_gui_path, tmp_path, scale):
    source = tmp_path / "source"
    (source / "sub/deep").mkdir(parents=True)
    (source / "alpha.txt").write_text("Alpha needle here", encoding="utf-8")
    (source / "empty.txt").touch()
    phrase = "caff\u00e8 \u6771\u4eac Needle"
    (source / "sub/boundary.txt").write_text("a" * 65534 + phrase, encoding="utf-8")
    (source / "sub/deep/wide.txt").write_text("a" * 32767 + phrase, encoding="utf-16-le")
    (source / "big-endian.txt").write_text("a" * 32767 + phrase, encoding="utf-16-be")
    (source / "latin.txt").write_text("caf\u00e9 Needle", encoding="latin-1")
    reports = run_search(peare_gui_path, tmp_path, source, [
        {"name": "*.txt", "recursive": False},
        {"name": "boundary;*.missing", "navigate": "sub/boundary.txt"},
        {"name": "alpha.txt", "content": "NEEDLE"},
        {"name": "alpha.txt", "content": "NEEDLE", "case_sensitive": True},
        {"name": "boundary.txt", "content": phrase},
        {"name": "wide.txt", "content": phrase, "encoding": 1},
        {"name": "big-endian.txt", "content": phrase, "encoding": 2},
        {"name": "latin.txt", "content": "caf\u00e9", "encoding": 3},
        {"name": "boundary.txt", "content": phrase.encode("utf-8").hex(" "), "encoding": 4},
        {"name": "empty.txt", "content": "missing"},
        {"content": "0 g", "encoding": 4, "invalid": True},
        {"content": "123", "encoding": 4, "invalid": True},
        {"content": "not present", "cancel": True},
        {"name": "alpha.txt"},
    ], scale=scale, close_running=True)
    assert paths(reports[0]) == ["alpha.txt", "big-endian.txt", "empty.txt", "latin.txt"]
    assert paths(reports[1]) == ["sub/boundary.txt"]
    assert reports[1]["selected"] == "boundary.txt" and reports[1]["deferred"]
    assert reports[1]["preview_renderers"] == 0
    assert reports[0]["summary"]["bytes_read"] == reports[1]["summary"]["bytes_read"] == 0
    assert paths(reports[2]) == ["alpha.txt"]
    assert paths(reports[3]) == []
    for index, expected in [(4, "sub/boundary.txt"), (5, "sub/deep/wide.txt"),
                            (6, "big-endian.txt"), (7, "latin.txt"), (8, "sub/boundary.txt")]:
        assert paths(reports[index]) == [expected]
        assert reports[index]["summary"]["errors"] == 0
    assert reports[4]["results"][0]["offset"] == 65534
    assert reports[5]["results"][0]["offset"] == reports[6]["results"][0]["offset"] == 32767
    assert reports[8]["results"][0]["offset"] == 65534
    assert not reports[9]["results"]
    assert reports[10]["invalid_rejected"] and reports[11]["invalid_rejected"]
    assert reports[12]["summary"]["cancelled"] and not reports[12]["summary"]["limited"]
    assert paths(reports[13]) == ["alpha.txt"]
    assert reports[14]["closed_and_reopened"]


@pytest.mark.parametrize("scope", ["", "nested"])
@pytest.mark.parametrize("scale", ["1", "1.5"])
def test_search_tracked_archive_and_scopes(peare_gui_path, tmp_path, scope, scale):
    source = ROOT / "tests/formats/7z/fixtures/explicit-directories.7z"
    reports = run_search(peare_gui_path, tmp_path, source, [
        {"name": "*.txt;*.ini"},
        {"name": "*.txt;*.ini", "recursive": False},
        {"name": "settings.ini", "navigate": "nested/settings.ini"},
        {"name": "copyright.txt", "content": "Copyright"},
        {"name": "root-readme.txt", "scope": 1 if scope else 0},
    ], folder=scope, scale=scale)
    expected = ["nested/deep/copyright.txt", "nested/settings.ini"]
    if not scope:
        expected.append("root-readme.txt")
    assert paths(reports[0]) == expected
    assert paths(reports[1]) == (["nested/settings.ini"] if scope else ["root-readme.txt"])
    assert reports[0]["summary"]["bytes_read"] == 0
    assert reports[0]["summary"]["errors"] == 0
    assert paths(reports[2]) == ["nested/settings.ini"]
    assert reports[2]["selected"] == "settings.ini" and reports[2]["deferred"]
    assert paths(reports[3]) == ["nested/deep/copyright.txt"]
    assert paths(reports[4]) == ["root-readme.txt"]


def make_archive(tool, destination, directory, *, encrypted=False):
    arguments = [tool, "a", "-t7z" if encrypted else "-tzip", str(destination), "."]
    if encrypted:
        arguments.extend(["-mhe=on", "-pSearch-test-password"])
    result = subprocess.run(arguments, cwd=directory, capture_output=True, text=True, timeout=60, check=False)
    assert result.returncode == 0, result.stdout + result.stderr


@pytest.mark.parametrize("kind", ["archive", "local", "encrypted"])
def test_search_independent_nested_containers(peare_gui_path, tmp_path, kind):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required to create independent nested search samples")
    inner = tmp_path / "inner"
    inner.mkdir()
    (inner / "inside.txt").write_text("nested search payload Needle", encoding="utf-8")
    outer = tmp_path / "outer"
    outer.mkdir()
    make_archive(tool, outer / "capsule.payload", inner, encrypted=kind == "encrypted")
    (outer / "outside.txt").write_text("outside payload", encoding="utf-8")
    if kind == "archive":
        source = tmp_path / "outer.zip"
        make_archive(tool, source, outer)
    else:
        source = outer
    reports = run_search(peare_gui_path, tmp_path, source, [
        {"name": "inside.txt"},
        {"name": "inside.txt", "nested": True, "content": "Needle",
         "navigate": "" if kind == "encrypted" else "capsule.payload/inside.txt" if kind == "archive" else "inside.txt"},
        {"name": "inside.txt", "nested": True, "recursive": False},
    ])
    assert not reports[0]["results"] and reports[0]["summary"]["bytes_read"] == 0
    if kind == "encrypted":
        assert not reports[1]["results"]
        assert reports[1]["summary"]["errors"] > 0
    else:
        expected = "capsule.payload/inside.txt" if kind == "archive" else "inside.txt"
        assert paths(reports[1]) == paths(reports[2]) == [expected]
        assert reports[1]["results"][0]["offset"] == len("nested search payload ")
        assert reports[1]["summary"]["errors"] == 0
        assert reports[1]["selected"] == "inside.txt" and reports[1]["deferred"]
        assert reports[1]["preview_renderers"] == 0


def test_search_scope_inside_unexpanded_nested_container(peare_gui_path, tmp_path):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required to create independent nested search samples")
    inner = tmp_path / "inner"
    inner.mkdir()
    (inner / "inside.txt").write_text("nested scope", encoding="utf-8")
    outer = tmp_path / "outer"
    outer.mkdir()
    make_archive(tool, outer / "capsule.payload", inner)
    source = tmp_path / "outer.zip"
    make_archive(tool, source, outer)
    reports = run_search(peare_gui_path, tmp_path, source, [{"name": "inside.txt"}], folder="capsule.payload")
    assert paths(reports[0]) == ["capsule.payload/inside.txt"]
    assert reports[0]["summary"]["errors"] == 0


def test_search_reuses_current_archive_password(peare_gui_path, tmp_path):
    tool = _seven_zip_executable()
    if not tool:
        pytest.skip("7-Zip is required for the independent encrypted search sample")
    payloads = tmp_path / "payloads"
    payloads.mkdir()
    (payloads / "secret.txt").write_text("encrypted Needle", encoding="utf-8")
    source = tmp_path / "encrypted.7z"
    make_archive(tool, source, payloads, encrypted=True)
    reports = run_search(peare_gui_path, tmp_path, source,
                         [{"name": "secret.txt", "content": "Needle"}], password="Search-test-password")
    assert paths(reports[0]) == ["secret.txt"]
    assert reports[0]["summary"]["errors"] == 0


def test_search_native_filesystem_directories(peare_gui_path, tmp_path):
    source = ROOT / "tests/formats/floppy/fixtures/FD14-Floppy.zip"
    scope = "720k/x86BOOT.img"
    expected = json.loads((ROOT / "tests/formats/floppy/expected/FD14-Floppy.json").read_text(encoding="utf-8"))["tree"]
    names = sorted(row["path"] for row in expected if row["path"].startswith(scope + "/") and row["path"].endswith(".bat"))
    reports = run_search(peare_gui_path, tmp_path, source, [
        {"name": "*.bat"}, {"name": "*.bat", "recursive": False},
        {"name": "fasthelp.bat", "navigate": scope + "/freedos/bin/fasthelp.bat"},
    ], folder=scope)
    assert paths(reports[0]) == names
    assert paths(reports[1]) == [name for name in names if "/" not in name[len(scope) + 1:]]
    assert paths(reports[2]) == [scope + "/freedos/bin/fasthelp.bat"]
    assert all(report["summary"]["errors"] == 0 for report in reports)
    assert reports[2]["preview_renderers"] == 0


def test_search_executable_resource_path_and_deferred_preview(peare_gui_path, tmp_path):
    source = ROOT / "tests/formats/pe/fixtures/MerelliBattleShip.exe"
    target = ".rsrc/RT_GROUP_ICON/#32512/#0/#32512"
    reports = run_search(peare_gui_path, tmp_path, source, [{"name": "#32512", "navigate": target}])
    assert target in paths(reports[0])
    assert reports[0]["summary"]["bytes_read"] == 0
    assert reports[0]["summary"]["errors"] == 0
    assert reports[0]["preview_renderers"] == 0


def test_search_keeps_own_source_while_main_window_navigates(peare_gui_path, tmp_path):
    source = tmp_path / "search-source"
    source.mkdir()
    (source / "large.txt").write_text("search payload\n" * 300000 + "final needle", encoding="utf-8")
    other = tmp_path / "other-folder"
    other.mkdir()
    (other / "unrelated.txt").write_text("unrelated", encoding="utf-8")
    reports = run_search(peare_gui_path, tmp_path, source, [{
        "name": "large.txt", "content": "final needle", "browse_while_running": str(other),
        "navigate": "large.txt",
    }])
    assert paths(reports[0]) == ["large.txt"]
    assert reports[0]["selected"] == "large.txt" and reports[0]["deferred"]
    assert Path(reports[0]["selected_source"]) == source
    assert reports[0]["preview_renderers"] == 0
    assert reports[0]["heartbeats"] > 0

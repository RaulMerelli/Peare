import json
import xml.etree.ElementTree as ET

import pytest

import local_gate_cache as cache
import external_tools


def report(path, *, failure=False, name="test_case"):
    suite = ET.Element("testsuite")
    case = ET.SubElement(suite, "testcase", classname="test_example", name=name)
    if failure:
        ET.SubElement(case, "failure").text = "failed"
    ET.ElementTree(suite).write(path, encoding="utf-8")
    return path


def test_cache_requires_successful_evidence(tmp_path, monkeypatch):
    monkeypatch.setattr(cache, "CACHE", tmp_path / "cache")
    monkeypatch.setattr(cache, "input_state", lambda phase: {"inputs": {}, "context": {"key": "inputs"}})
    path = report(tmp_path / "result.xml", failure=True)
    with pytest.raises(ValueError, match="successful"):
        cache.save("windows", [path])


def test_cache_rejects_changed_inputs_and_evidence(tmp_path, monkeypatch):
    monkeypatch.setattr(cache, "CACHE", tmp_path / "cache")
    monkeypatch.setattr(cache, "input_state", lambda phase: {"inputs": {}, "context": {"key": "inputs"}})
    path = report(tmp_path / "result.xml")
    cache.save("windows", [path])
    assert cache.reusable("windows")
    monkeypatch.setattr(cache, "input_state", lambda phase: {"inputs": {}, "context": {"key": "changed"}})
    assert not cache.reusable("windows")
    monkeypatch.setattr(cache, "input_state", lambda phase: {"inputs": {}, "context": {"key": "inputs"}})
    report(path, name="different")
    assert not cache.reusable("windows")
    path.unlink()
    assert not cache.reusable("windows")


def test_suite_cache_requires_complete_current_collection(tmp_path, monkeypatch):
    monkeypatch.setattr(cache, "CACHE", tmp_path / "cache")
    monkeypatch.setattr(cache, "input_state", lambda phase: {"inputs": {}, "context": {"key": "inputs"}})
    path = report(tmp_path / "result.xml")
    collection = tmp_path / "collection.txt"
    collection.write_text("test_example.py::test_case\n", encoding="ascii")
    cache.save("tests", [path], collection)
    assert cache.reusable("tests", collection)
    collection.write_text("test_example.py::test_new\n", encoding="ascii")
    assert not cache.reusable("tests", collection)
    with pytest.raises(ValueError, match="incomplete"):
        cache.save("tests", [path], collection)


def test_phase_inputs_preserve_component_boundaries():
    assert cache.selected("src/app/main.cpp", "windows")
    assert not cache.selected("docs/user/GUI.md", "windows")
    assert not cache.selected("tests/test_writer.py", "cpp11")
    assert cache.selected("tests/check_cpp11.py", "cpp11")
    assert cache.selected("tests/test_writer.py", "tests")
    for phase in cache.NATIVE_PHASES:
        assert not cache.selected("tools/build/verify_local.ps1", phase)
        assert not cache.selected("tests/local_gate_cache.py", phase)
    assert cache.selected("tools/build/build_windows.bat", "windows")
    assert cache.selected("tools/build/build_android.cmd", "android")
    assert cache.selected("tools/build/verify_local.ps1", "tests")
    assert cache.selected("tests/local_gate_cache.py", "tests")


def test_native_windows_tar_does_not_use_git_path(tmp_path, monkeypatch):
    monkeypatch.setattr(external_tools.sys, "platform", "win32")
    monkeypatch.setenv("SystemRoot", str(tmp_path))
    directory = tmp_path / "System32"
    directory.mkdir()
    native = directory / "tar.exe"
    native.touch()
    monkeypatch.setattr(external_tools.shutil, "which", lambda name: "Git/usr/bin/tar.exe")
    assert external_tools.tar_executable() == str(native)
    native.unlink()
    assert external_tools.tar_executable() is None


def test_powershell_build_logs_support_utf16(tmp_path):
    path = tmp_path / "build.log"
    path.write_text("=== BUILD COMPLETED ===\n", encoding="utf-16")
    assert cache.successful_evidence(path)


def test_cpp11_cache_rejects_partial_target_coverage(tmp_path, monkeypatch):
    path = tmp_path / "compiler.json"
    path.write_text(json.dumps([{"source": "partial.cpp", "command": ["g++"], "exit_code": 0}]), encoding="ascii")
    monkeypatch.setattr(cache, "cpp11_commands", lambda compiler: {("complete.cpp", ("g++",))})
    with pytest.raises(ValueError, match="compiler commands"):
        cache.save("cpp11", [path])


@pytest.mark.parametrize("name", ["PEARE_OPENER_LIB", "PEARE_DECODER_LIB", "PEARE_WRITER_LIB",
                                 "PEARE_GUI_EXE", "QT_QPA_PLATFORM_PLUGIN_PATH"])
def test_runtime_cache_distinguishes_relative_and_absolute_paths(tmp_path, monkeypatch, name):
    path = tmp_path / "runtime"
    path.mkdir()
    monkeypatch.chdir(tmp_path)
    absolute = cache.runtime_environment({name: str(path)})
    relative = cache.runtime_environment({name: "runtime"})
    assert absolute != relative
    assert relative == cache.runtime_environment({name: "runtime"})
    assert "runtime" not in relative.values()


def test_native_cache_reuses_legacy_control_only_changes(tmp_path, monkeypatch):
    monkeypatch.setattr(cache, "CACHE", tmp_path / "cache")
    before = {"inputs": {"src/example.cpp": "source", "tools/build/verify_local.ps1": "old-gate",
                         "tests/local_gate_cache.py": "old-cache"}, "context": {"compiler": "same"}}
    monkeypatch.setattr(cache, "input_state", lambda phase: before)
    evidence = report(tmp_path / "result.xml")
    cache.save("windows", [evidence])
    after = {"inputs": {"src/example.cpp": "source"}, "context": {"compiler": "same"}}
    monkeypatch.setattr(cache, "input_state", lambda phase: after)
    assert cache.reusable("windows")
    after["inputs"]["src/example.cpp"] = "changed-source"
    assert not cache.reusable("windows")
    after["inputs"]["src/example.cpp"] = "source"
    after["context"]["compiler"] = "changed-compiler"
    assert not cache.reusable("windows")


def test_native_cache_rejects_tampered_input_records(tmp_path, monkeypatch):
    monkeypatch.setattr(cache, "CACHE", tmp_path / "cache")
    monkeypatch.setattr(cache, "input_state", lambda phase: {"inputs": {}, "context": {}})
    evidence = report(tmp_path / "result.xml")
    cache.save("windows", [evidence])
    path = cache.CACHE / "windows.json"
    data = json.loads(path.read_text(encoding="utf-8"))
    data["state"]["inputs"]["tools/build/verify_local.ps1"] = "tampered"
    path.write_text(json.dumps(data), encoding="utf-8")
    assert not cache.reusable("windows")

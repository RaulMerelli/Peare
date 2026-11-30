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

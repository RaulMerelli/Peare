import hashlib
import json
import subprocess
from pathlib import Path

import pytest

from test_gui_archive_test import _qt_environment
from test_writer import _seven_zip_executable

ROOT = Path(__file__).resolve().parents[1]


@pytest.mark.parametrize("kind", ["archive", "local", "encrypted"])
@pytest.mark.parametrize("scale", ["1", "1.5"])
def test_navigation_restores_selection_filter_and_scroll(peare_gui_path, tmp_path, kind, scale):
    if kind == "archive":
        source = ROOT / "tests/formats/7z/fixtures/explicit-directories.7z"
    else:
        source = tmp_path / "folder"
        (source / "empty").mkdir(parents=True)
        (source / "nested/deep").mkdir(parents=True)
        for name in ["root-readme.txt", "nested/settings.ini", "nested/deep/copyright.txt"]:
            (source / name).write_text(name, encoding="ascii")
        for index in range(80):
            (source / f"entry-{index:03}.txt").write_text("navigation payload", encoding="ascii")
        if kind == "encrypted":
            seven_zip = _seven_zip_executable()
            if not seven_zip:
                pytest.skip("7-Zip is required to create the independent encrypted navigation sample")
            archive = tmp_path / "encrypted.7z"
            created = subprocess.run(
                [seven_zip, "a", "-t7z", "-mhe=on", "-pGui-history-test", str(archive), "."],
                cwd=source, capture_output=True, text=True, timeout=60, check=False,
            )
            assert created.returncode == 0, created.stdout + created.stderr
            source = archive
    inputs = [source] if source.is_file() else sorted(path for path in source.rglob("*") if path.is_file())
    before = {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs}
    environment = _qt_environment(ROOT, peare_gui_path)
    environment["QT_SCALE_FACTOR"] = scale
    if kind == "local":
        environment["PEARE_GUI_HISTORY_STRESS"] = "1"
    if kind == "encrypted":
        environment["PEARE_GUI_TEST_PASSWORD"] = "Gui-history-test"
    report_path = tmp_path / "navigation.json"
    result = subprocess.run(
        [str(peare_gui_path), "--gui-test-navigation", str(source), str(report_path),
         str(tmp_path / "navigation.png")],
        capture_output=True, text=True, env=environment, timeout=180, check=False,
    )
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(report_path.read_text(encoding="utf-8"))
    expected_steps = [
        "enter-folder", "back-restores-selection", "forward-restores-selection",
        "up-selects-departed-folder", "empty-folder-1", "empty-folder-2", "backspace-parent",
        "source-back-context", "root-up-to-local", "root-back-context", "root-forward-context",
        "absolute-source-address", "absolute-back-context", "absolute-forward-context",
        "ancestor-menu-cancel", "ancestor-root-jump", "history-jump", "forward-history-jump",
        "source-ancestor-jump", "clear-navigation-history",
    ]
    if kind == "local":
        expected_steps.append("history-overflow")
        assert report["stress_history_entries"] == 128
    assert [step["step"] for step in report["steps"]] == expected_steps
    keyboard_step = next(step for step in report["steps"] if step["step"] == "backspace-parent")
    assert keyboard_step["active_window"] and keyboard_step["focus"] == "browserDetails"
    commands = report["keyboard_commands"]
    assert [row["command"] for row in commands] == [
        "Ctrl+L", "Ctrl+F", "Ctrl+A in filter", "F3", "Alt+F7", "Alt+E", "Alt+D Edit",
        "Alt+E without toolbar", "F3 with hidden panes",
    ]
    assert all(row["passed"] for row in commands)
    assert commands[5]["applicable"] == (kind != "local")
    assert commands[7]["applicable"] == (kind != "local")
    assert all(0 <= step["elapsed_ms"] < 10000 for step in report["steps"])
    assert {str(path): hashlib.sha256(path.read_bytes()).hexdigest() for path in inputs} == before

import base64
import json
import ntpath
import os
from pathlib import Path
import shutil
import subprocess
import sys

import pytest


ROOT = Path(__file__).resolve().parents[1]
GATE = ROOT / "tools/build/verify_local.ps1"
WORKFLOW = ROOT / ".github/workflows/build.yml"
BUILD = "        run: cmake --build build --config Release --parallel 2"


def _gate_functions(tmp_path, names, body, workflow=None):
    powershell = shutil.which("powershell.exe") or shutil.which("pwsh")
    if not powershell:
        pytest.skip("PowerShell is not available")
    workflow_path = tmp_path / "workflow.yml"
    if workflow is not None:
        workflow_path.write_text(workflow, encoding="utf-8")
    quote = lambda path: str(path).replace("'", "''")
    script = r"""
$ErrorActionPreference = 'Stop'
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile('__GATE__', [ref]$null, [ref]$errors)
if ($errors) { throw 'Gate syntax is invalid.' }
$root = '__ROOT__'
$qtWindows = '__QT__'
foreach ($name in @(__NAMES__)) {
    $definition = $ast.Find({ param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq $name
    }, $true)
    if (-not $definition) { throw "Missing function: $name" }
    Invoke-Expression $definition.Extent.Text
}
""".replace("__GATE__", quote(GATE)).replace("__ROOT__", quote(ROOT)).replace(
        "__QT__", quote(tmp_path / "qt")).replace("__NAMES__", ",".join(f"'{name}'" for name in names))
    if workflow is not None:
        script += "\nfunction Get-Content { [IO.File]::ReadAllText('" + quote(workflow_path) + "') }\n"
    environment = dict(os.environ)
    environment["PSModuleAnalysisCachePath"] = str(ROOT / "tmp/powershell-module-analysis-cache")
    result = subprocess.run([powershell, "-NoProfile", "-NonInteractive", "-Command", script + body],
                            cwd=ROOT, env=environment, capture_output=True, text=True, timeout=120, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    return json.loads(result.stdout.splitlines()[-1])


CHECK = r"""
$passed = $false
$message = ''
try { __CHECK__; $passed = $true }
catch { $message = $_.Exception.Message }
@{passed=$passed; message=$message} | ConvertTo-Json -Compress
"""


def test_linux_build_requires_the_bounded_command(tmp_path):
    commands = [
        "cmake --build build --config Release --parallel 2",
        "cmake --build build --config Release --parallel",
        "cmake --build build --config Release --parallel 0",
        "cmake --build build --config Release --parallel 3",
        "cmake --build build --config Release --parallel 20",
        "cmake --build build --config Release --parallel 2 -- -j",
        "cmake --build build --config Release --parallel 2 -- -j20",
        "cmake --build build --config Release --parallel 2\n          -- -j",
        "|\n          cmake --build build --config Release --parallel 2\n          cmake --build build --parallel",
        "cmake --build build --config Release --parallel 2\n        run: cmake --build build --parallel",
        "cmake --build build --config Release --parallel # --parallel 2",
    ]
    source = WORKFLOW.read_text(encoding="utf-8")
    cases = [{
        "workflow": source.replace(BUILD, "        run: " + command, 1),
        "expected": "        run: " + command == BUILD,
    } for command in commands]
    cases_path = tmp_path / "linux-build-contract-cases.json"
    cases_path.write_text("\n".join(
        f"{str(case['expected']).lower()}\t{base64.b64encode(case['workflow'].encode()).decode()}"
        for case in cases), encoding="ascii")
    workflow_path = tmp_path / "workflow.yml"
    body = r"""
$cases = [IO.File]::ReadAllLines('__CASES__')
$results = @()
foreach ($line in $cases) {
    $parts = $line.Split([char]9, 2)
    $expected = $parts[0] -eq 'true'
    $workflow = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($parts[1]))
    [IO.File]::WriteAllText('__WORKFLOW__', $workflow)
    $passed = $false
    $message = ''
    try { Assert-CiLinuxBuildContract; $passed = $true }
    catch { $message = $_.Exception.Message }
    $results += @{passed=$passed; expected=$expected; message=$message}
}
@{caseCount=$cases.Count; resultCount=$results.Count; results=@($results)} | ConvertTo-Json -Compress
""".replace("__CASES__", str(cases_path).replace("'", "''")).replace(
        "__WORKFLOW__", str(workflow_path).replace("'", "''"))
    results = _gate_functions(tmp_path, ["Assert-CiLinuxBuildContract"], body, "")
    assert results["caseCount"] == len(cases), results
    assert results["resultCount"] == len(cases), results
    for case, result in zip(cases, results["results"]):
        assert result["passed"] is case["expected"], result
        if not result["passed"]:
            assert "parallel limit of 2" in result["message"]


def test_linux_limit_cannot_be_satisfied_by_another_step(tmp_path):
    workflow = WORKFLOW.read_text(encoding="utf-8").replace(
        "      - name: Build\n" + BUILD, "      - name: Build without limit\n" + BUILD, 1)
    result = _gate_functions(tmp_path, ["Assert-CiLinuxBuildContract"],
                             CHECK.replace("__CHECK__", "Assert-CiLinuxBuildContract"), workflow)
    assert not result["passed"] and "build step is missing" in result["message"], result


@pytest.mark.parametrize("replacement", [
    r"PEARE_GUI_EXE: dist\Peare.exe",
    r"PEARE_GUI_EXE: C:\runtime\Peare.exe",
    r"PEARE_GUI_EXE: dist\Peare.exe.old",
    "PEARE_GUI_EXE: dist\\Peare.exe\n          PEARE_GUI_EXE: other\\Peare.exe",
])
def test_ci_runtime_contract_rejects_changed_or_duplicate_paths(tmp_path, replacement):
    original = r"PEARE_GUI_EXE: dist\Peare.exe"
    workflow = WORKFLOW.read_text(encoding="utf-8").replace(original, replacement)
    result = _gate_functions(tmp_path, ["Assert-CiTestEnvironment"],
                             CHECK.replace("__CHECK__", "Assert-CiTestEnvironment"), workflow)
    assert result["passed"] == (replacement == original), result


def test_ci_test_contract_requires_four_bounded_workers(tmp_path):
    workflow = WORKFLOW.read_text(encoding="utf-8").replace(
        '          PEARE_TEST_WORKERS: "4"\n', "")
    result = _gate_functions(tmp_path, ["Assert-CiTestEnvironment"],
                             CHECK.replace("__CHECK__", "Assert-CiTestEnvironment"), workflow)
    assert not result["passed"] and "PEARE_TEST_WORKERS" in result["message"], result


def test_high_memory_tests_share_a_serial_xdist_group():
    runner = (ROOT / "tests/run_tests.py").read_text(encoding="utf-8")
    formats = (ROOT / "tests/test_formats.py").read_text(encoding="utf-8")
    writer = (ROOT / "tests/test_writer.py").read_text(encoding="utf-8")
    empty_writer = (ROOT / "tests/test_writer_empty_creation.py").read_text(encoding="utf-8")
    assert '["-n", workers, "--dist=loadgroup"]' in runner
    assert 'pytest.mark.xdist_group("high-memory")' in formats
    assert '@pytest.mark.xdist_group("high-memory")' in writer
    assert '@pytest.mark.xdist_group("high-memory")' in empty_writer


@pytest.mark.parametrize("directory,plugins", [
    (r"build-windows\Release", r"build-windows\test-plugins\platforms"),
    ("dist", r"build\test-plugins\platforms"),
])
def test_local_gate_supplies_relative_runtime_paths(tmp_path, directory, plugins):
    body = "Set-CiRuntimeEnvironment -RuntimeDirectory '" + directory + "' -PlatformPluginDirectory '" + plugins + "'\n"
    body += r"""
@{opener=$env:PEARE_OPENER_LIB; decoder=$env:PEARE_DECODER_LIB; writer=$env:PEARE_WRITER_LIB;
  gui=$env:PEARE_GUI_EXE; plugins=$env:QT_QPA_PLATFORM_PLUGIN_PATH;
  qtPlugins=$env:QT_PLUGIN_PATH; platform=$env:QT_QPA_PLATFORM} | ConvertTo-Json -Compress
"""
    result = _gate_functions(tmp_path, ["Set-CiRuntimeEnvironment"], body)
    for name, leaf in {"opener": "PeareOpener.dll", "decoder": "PeareDecoder.dll",
                       "writer": "PeareWriter.dll", "gui": "Peare.exe"}.items():
        assert not ntpath.isabs(result[name])
        assert result[name].replace("\\", "/") == directory.replace("\\", "/") + "/" + leaf
    assert result["plugins"].replace("\\", "/") == plugins.replace("\\", "/")
    assert not ntpath.isabs(result["plugins"])
    assert Path(result["qtPlugins"]).is_absolute()
    assert result["platform"] == "offscreen"


def test_runtime_setup_rejects_absolute_paths(tmp_path):
    body = CHECK.replace("__CHECK__", "Set-CiRuntimeEnvironment -RuntimeDirectory '/absolute/runtime'")
    result = _gate_functions(tmp_path, ["Set-CiRuntimeEnvironment"], body)
    assert not result["passed"] and "must be relative" in result["message"], result


def test_contract_checks_precede_all_receipt_shortcuts():
    source = GATE.read_text(encoding="utf-8")
    shortcut = source.index('if ($Mode -eq "prepush")')
    for call in ("Assert-CiLinuxBuildContract", "Assert-CiTestEnvironment"):
        assert source.count("\n" + call + "\n") == 1
        assert source.index("\n" + call + "\n") < shortcut
    assert source.index("\nSet-CiRuntimeEnvironment\n") < source.index('Test-PhaseCache "tests"')


def test_local_gate_reuses_android_build_directory():
    source = GATE.read_text(encoding="utf-8")
    assert '$env:PEARE_REUSE_ANDROID_BUILD = "1"' in source
    assert '"=== ANDROID BUILD SUCCEEDED ==="' in source
    assert '"build-android\\android-build\\build\\outputs\\apk\\debug\\android-build-debug.apk"' in source


@pytest.mark.parametrize("result,expected", [("0", True), ("1", False), ("bad", False)])
def test_wait_logged_process_reads_wrapper_exit_code(tmp_path, result, expected):
    stdout = tmp_path / "stdout.log"
    stderr = tmp_path / "stderr.log"
    code = tmp_path / "local-gate-android-package.exit-code.txt"
    stdout.write_text("", encoding="utf-8")
    stderr.write_text("", encoding="utf-8")
    code.write_text(result, encoding="ascii")
    body = r"""
$tmpRoot = '__TMP__'
$process = [pscustomobject]@{HasExited=$true; ExitCode=$null}
$process | Add-Member -MemberType ScriptMethod -Name WaitForExit -Value { return $true }
$process | Add-Member -MemberType ScriptMethod -Name Refresh -Value { }
$run = [pscustomobject]@{Process=$process; Stdout='__STDOUT__'; Stderr='__STDERR__'; Name='local-gate-android-package'}
$passed = $true
try { Wait-LoggedProcess $run } catch { $passed = $false }
@{passed=$passed} | ConvertTo-Json -Compress
""".replace("__TMP__", str(tmp_path)).replace("__STDOUT__", str(stdout)).replace(
        "__STDERR__", str(stderr))
    outcome = _gate_functions(tmp_path, ["Wait-LoggedProcess"], body)
    assert outcome["passed"] is expected


def test_runtime_environment_has_no_later_absolute_override(tmp_path):
    body = r"""
$fields = @('env:PEARE_OPENER_LIB', 'env:PEARE_DECODER_LIB', 'env:PEARE_WRITER_LIB',
            'env:PEARE_GUI_EXE', 'env:QT_QPA_PLATFORM_PLUGIN_PATH')
$assignments = $ast.FindAll({param($node)
    $node -is [System.Management.Automation.Language.AssignmentStatementAst] -and
    $node.Left -is [System.Management.Automation.Language.VariableExpressionAst] -and
    $fields -contains $node.Left.VariablePath.UserPath
}, $true)
$outside = @()
foreach ($assignment in $assignments) {
    $parent = $assignment.Parent
    while ($parent -and $parent -isnot [System.Management.Automation.Language.FunctionDefinitionAst]) {
        $parent = $parent.Parent
    }
    if (-not $parent -or $parent.Name -ne 'Set-CiRuntimeEnvironment') {
        $outside += $assignment.Left.VariablePath.UserPath
    }
}
@{fields=@($assignments | ForEach-Object {$_.Left.VariablePath.UserPath} | Sort-Object -Unique);
  outside=@($outside)} | ConvertTo-Json -Compress
"""
    result = _gate_functions(tmp_path, [], body)
    assert set(result["fields"]) == {"env:PEARE_OPENER_LIB", "env:PEARE_DECODER_LIB",
                                     "env:PEARE_WRITER_LIB", "env:PEARE_GUI_EXE",
                                     "env:QT_QPA_PLATFORM_PLUGIN_PATH"}
    assert result["outside"] == []


def test_quota_scan_counts_nested_files_through_gate(tmp_path):
    (tmp_path / "entry.txt").write_text("abc", encoding="ascii")
    nested = tmp_path / "nested"
    nested.mkdir()
    (nested / "entry.txt").write_text("xy", encoding="ascii")
    python = sys.executable.replace("'", "''")
    body = (
        f"\nfunction Invoke-QuotaPython {{ & '{python}' @($args | Select-Object -Skip 1) }}\n"
        "$inputPython = 'Invoke-QuotaPython'\n"
        "@{total=(Get-DirectoryBytes '" + str(tmp_path).replace("'", "''") +
        "')} | ConvertTo-Json -Compress"
    )
    result = _gate_functions(tmp_path, ["Get-DirectoryBytes"], body)
    assert result["total"] == 5

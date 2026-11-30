import json
from pathlib import Path
import shutil
import subprocess

import pytest


@pytest.mark.parametrize("mode,message", [
    ("clean", ""),
    ("dirty", "Tracked working-tree changes"),
    ("untracked", "Untracked project files"),
    ("changed-index", "The staged tree changed"),
    ("git-error", "failed"),
])
def test_local_gate_receipt_requires_the_tested_tree(mode, message):
    powershell = shutil.which("powershell.exe") or shutil.which("pwsh")
    if not powershell:
        pytest.skip("PowerShell is not available")
    path = (Path(__file__).resolve().parents[1] / "tools/build/verify_local.ps1").as_posix().replace("'", "''")
    script = r"""
$ErrorActionPreference = 'Stop'
$errors = $null
$ast = [System.Management.Automation.Language.Parser]::ParseFile('__PATH__', [ref]$null, [ref]$errors)
if ($errors) { throw 'Gate syntax is invalid.' }
foreach ($name in @('Invoke-Git', 'Assert-WorkingTreeMatchesIndex', 'Assert-TestedTree')) {
    $definition = $ast.Find({ param($node)
        $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq $name
    }, $true)
    if (-not $definition) { throw "Missing function: $name" }
    Invoke-Expression $definition.Extent.Text
}
function git {
    $arguments = @($args)
    $global:LASTEXITCODE = 0
    if ($arguments[0] -eq 'diff' -and '__MODE__' -eq 'dirty') { $global:LASTEXITCODE = 1 }
    if ($arguments[0] -eq 'ls-files' -and '__MODE__' -eq 'untracked') { 'new-source.cpp' }
    if ($arguments[0] -eq 'write-tree') {
        if ('__MODE__' -eq 'git-error') { $global:LASTEXITCODE = 2 }
        elseif ('__MODE__' -eq 'changed-index') { 'different-tree' }
        else { 'tested-tree' }
    }
}
$passed = $false
$message = ''
try { Assert-TestedTree -ExpectedTree 'tested-tree'; $passed = $true }
catch { $message = $_.Exception.Message }
@{passed=$passed; message=$message} | ConvertTo-Json -Compress
""".replace("__PATH__", path).replace("__MODE__", mode)
    result = subprocess.run([powershell, "-NoProfile", "-NonInteractive", "-Command", script],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(result.stdout)
    assert report["passed"] == (mode == "clean"), report
    assert message in report["message"], report


@pytest.mark.parametrize("hit", [False, True])
def test_phase_cache_keeps_diagnostics_out_of_its_boolean_result(hit):
    powershell = shutil.which("powershell.exe") or shutil.which("pwsh")
    if not powershell:
        pytest.skip("PowerShell is not available")
    path = (Path(__file__).resolve().parents[1] / "tools/build/verify_local.ps1").as_posix().replace("'", "''")
    script = r"""
$ast = [System.Management.Automation.Language.Parser]::ParseFile('__PATH__', [ref]$null, [ref]$null)
$definition = $ast.Find({ param($node)
    $node -is [System.Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Test-PhaseCache'
}, $true)
Invoke-Expression $definition.Extent.Text
function Invoke-CacheProbe { $global:LASTEXITCODE = __CODE__; 'Cache diagnostic' }
$python = 'Invoke-CacheProbe'
$results = @(Test-PhaseCache 'windows')
@{count=$results.Count; value=$results[-1]; type=$results[-1].GetType().FullName} | ConvertTo-Json -Compress
""".replace("__PATH__", path).replace("__CODE__", "0" if hit else "1")
    result = subprocess.run([powershell, "-NoProfile", "-NonInteractive", "-Command", script],
                            capture_output=True, text=True, timeout=30, check=False)
    assert result.returncode == 0, result.stdout + result.stderr
    report = json.loads(result.stdout.splitlines()[-1])
    assert report == {"count": 1, "value": hit, "type": "System.Boolean"}

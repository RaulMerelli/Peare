param(
    [ValidateSet("full", "precommit", "prepush")]
    [string]$Mode = "full"
)

$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
Set-Location $root
$tmpRoot = Join-Path $root "tmp"
$testOutput = Join-Path $root "tests\output"
$receipt = Join-Path $tmpRoot "local-gate-pass.txt"
$limitBytes = [long]10000000000

function Invoke-Git {
    param([string[]]$GitArgs)
    $output = & git @GitArgs
    if ($LASTEXITCODE -ne 0) { throw "git $($GitArgs -join ' ') failed." }
    return ($output | Out-String).Trim()
}

function Get-TempBytes {
    return Get-DirectoryBytes $tmpRoot
}

function Get-DirectoryBytes {
    param([string]$Directory)
    if (-not (Test-Path $Directory)) { return 0L }
    [long]$total = 0
    $pending = New-Object 'System.Collections.Generic.Stack[string]'
    $pending.Push($Directory)
    while ($pending.Count -gt 0) {
        $directory = $pending.Pop()
        try {
            $entries = [System.IO.Directory]::GetFileSystemEntries($directory)
        } catch [System.IO.DirectoryNotFoundException] {
            continue
        } catch [System.IO.FileNotFoundException] {
            continue
        }
        foreach ($entry in $entries) {
            try {
                $attributes = [System.IO.File]::GetAttributes($entry)
            } catch [System.IO.DirectoryNotFoundException] {
                continue
            } catch [System.IO.FileNotFoundException] {
                continue
            }
            if (($attributes -band [System.IO.FileAttributes]::Directory) -ne 0) {
                if (($attributes -band [System.IO.FileAttributes]::ReparsePoint) -eq 0) {
                    $pending.Push($entry)
                }
                continue
            }
            try {
                $file = [System.IO.FileInfo]::new($entry)
                $total += $file.Length
            } catch [System.IO.DirectoryNotFoundException] {
                continue
            } catch [System.IO.FileNotFoundException] {
                continue
            }
        }
    }
    return $total
}

function Get-TestOutputBytes {
    return Get-DirectoryBytes $testOutput
}

function Assert-WorkingTreeMatchesIndex {
    & git diff --quiet
    if ($LASTEXITCODE -ne 0) {
        throw "Tracked working-tree changes must be staged before the local gate."
    }
    $untracked = Invoke-Git @("ls-files", "--others", "--exclude-standard")
    if ($untracked) {
        throw "Untracked project files must be staged or ignored before the local gate."
    }
}

function Assert-TestedTree {
    param([string]$ExpectedTree)
    Assert-WorkingTreeMatchesIndex
    $currentTree = Invoke-Git @("write-tree")
    if ($currentTree -ne $ExpectedTree) { throw "The staged tree changed during the local gate." }
}

function Assert-CiTestEnvironment {
    $workflow = Get-Content -LiteralPath (Join-Path $root ".github\workflows\build.yml") -Raw
    foreach ($job in @("linux", "windows")) {
        $jobMatch = [regex]::Match($workflow,
            "(?ms)^  ${job}:\r?\n(?<body>.*?)(?=^  [A-Za-z_][A-Za-z0-9_]*:\r?\n|\z)")
        if (-not $jobMatch.Success) { throw "CI job '$job' is missing." }
        $stepMatch = [regex]::Match($jobMatch.Groups["body"].Value,
            "(?ms)^      - name: Run Opener tests\r?\n(?<body>.*?)(?=^      - |\z)")
        if (-not $stepMatch.Success) { throw "CI test step is missing from '$job'." }
        $envMatch = [regex]::Match($stepMatch.Groups["body"].Value,
            "(?ms)^        env:\r?\n(?<body>(?:^          .*\r?\n)+)")
        if (-not $envMatch.Success) { throw "CI test environment is missing from '$job'." }
        $envLines = $envMatch.Groups["body"].Value
        $required = if ($job -eq "linux") {
            @('PEARE_OPENER_LIB: dist/libPeareOpener.so',
              'PEARE_TEST_WORKERS: "4"',
              'QT_QPA_PLATFORM: offscreen',
              'QT_QPA_PLATFORM_PLUGIN_PATH: ${{ env.QT_ROOT_DIR }}/plugins/platforms')
        } else {
            @('PEARE_OPENER_LIB: dist\PeareOpener.dll',
              'PEARE_DECODER_LIB: dist\PeareDecoder.dll',
              'PEARE_WRITER_LIB: dist\PeareWriter.dll',
              'PEARE_GUI_EXE: dist\Peare.exe',
              'PEARE_TEST_WORKERS: "2"',
              'QT_QPA_PLATFORM: offscreen',
              'QT_QPA_PLATFORM_PLUGIN_PATH: build\test-plugins\platforms')
        }
        foreach ($setting in $required) {
            $key = $setting.Split(':')[0]
            $values = [regex]::Matches($envLines,
                "(?m)^          $([regex]::Escape($key)):[^\r\n]*")
            if ($values.Count -ne 1 -or $values[0].Value.Trim() -cne $setting) {
                throw "CI test environment '$job' is missing '$setting'."
            }
        }
    }
}

function Assert-CiLinuxBuildContract {
    $workflow = Get-Content -LiteralPath (Join-Path $root ".github\workflows\build.yml") -Raw
    $jobMatch = [regex]::Match($workflow,
        "(?ms)^  linux:\r?\n(?<body>.*?)(?=^  [A-Za-z_][A-Za-z0-9_]*:\r?\n|\z)")
    if (-not $jobMatch.Success) { throw "CI job 'linux' is missing." }
    $linuxJob = $jobMatch.Groups["body"].Value
    foreach ($required in @(
        "runs-on: ubuntu-22.04",
        'version: "5.15.2"',
        "host: linux",
        "target: desktop",
        "arch: gcc_64",
        "-DPEARE_CXX_STANDARD=11",
        "test -x dist/Peare",
        "test -f dist/libPeareOpener.so",
        "test -f dist/libPeareDecoder.so",
        "test -f dist/libPeareWriter.so")) {
        if (-not $linuxJob.Contains($required)) {
            throw "Linux CI build contract is missing '$required'."
        }
    }
    $buildStep = [regex]::Match($linuxJob,
        "(?ms)^      - name: Build\r?\n(?<body>.*?)(?=^      - |\z)")
    if (-not $buildStep.Success) { throw "Linux CI build step is missing." }
    if ($buildStep.Groups["body"].Value.Trim() -cne
        "run: cmake --build build --config Release --parallel 2") {
        throw "Linux CI build must use an explicit parallel limit of 2."
    }
}

function Set-CiRuntimeEnvironment {
    param([string]$RuntimeDirectory = "build-windows\Release",
          [string]$PlatformPluginDirectory = "build-windows\test-plugins\platforms")
    if ([IO.Path]::IsPathRooted($RuntimeDirectory) -or
        [IO.Path]::IsPathRooted($PlatformPluginDirectory)) {
        throw "CI runtime paths must be relative to the repository root."
    }
    $env:PEARE_OPENER_LIB = Join-Path $RuntimeDirectory "PeareOpener.dll"
    $env:PEARE_DECODER_LIB = Join-Path $RuntimeDirectory "PeareDecoder.dll"
    $env:PEARE_WRITER_LIB = Join-Path $RuntimeDirectory "PeareWriter.dll"
    $env:PEARE_GUI_EXE = Join-Path $RuntimeDirectory "Peare.exe"
    $env:QT_QPA_PLATFORM = "offscreen"
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = $PlatformPluginDirectory
    $env:QT_PLUGIN_PATH = Join-Path $qtWindows "plugins"
    $env:PEARE_TEST_WORKERS = "2"
}

function Test-PhaseCache {
    param([string]$Phase, [string]$Collection = "")
    $arguments = @("tests/local_gate_cache.py", "check", $Phase)
    if ($Collection) { $arguments += @("--collection", $Collection) }
    & $python -3.12 @arguments | ForEach-Object { Write-Host $_ }
    return $LASTEXITCODE -eq 0
}

function Save-PhaseCache {
    param([string]$Phase, [string]$Evidence, [string]$Collection = "")
    $arguments = @("tests/local_gate_cache.py", "record", $Phase, "--evidence", $Evidence)
    if ($Collection) { $arguments += @("--collection", $Collection) }
    & $python -3.12 @arguments
    if ($LASTEXITCODE -ne 0) { throw "Could not save the $Phase result." }
}

function Start-LoggedProcess {
    param([string]$FilePath, [string[]]$Arguments, [string]$LogName)
    $stdout = Join-Path $tmpRoot "$LogName.stdout.log"
    $stderr = Join-Path $tmpRoot "$LogName.stderr.log"
    Remove-Item -LiteralPath $stdout, $stderr -Force -ErrorAction SilentlyContinue
    $process = Start-Process -FilePath $FilePath -ArgumentList $Arguments `
        -WorkingDirectory $root -NoNewWindow -PassThru `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    return [pscustomobject]@{ Process = $process; Stdout = $stdout; Stderr = $stderr; Name = $LogName }
}

function Stop-LoggedProcess {
    param($Run)
    if ($Run -and -not $Run.Process.HasExited) {
        & taskkill.exe /PID $Run.Process.Id /T /F | Out-Null
        $Run.Process.WaitForExit()
    }
}

function Wait-LoggedProcess {
    param($Run)
    $process = $Run.Process
    while (-not $process.WaitForExit(1000)) {
        $process.Refresh()
        $used = Get-TempBytes
        $testUsed = Get-TestOutputBytes
        if (($used + $testUsed) -ge $limitBytes) {
            Stop-LoggedProcess $Run
            throw "Test output reached the 10 GB limit; stopped the test process."
        }
    }
    $process.WaitForExit()
    $process.Refresh()
    Get-Content -LiteralPath $Run.Stdout
    Get-Content -LiteralPath $Run.Stderr
    $exitCode = $process.ExitCode
    if ($null -eq $exitCode) {
        $resultPath = Join-Path $tmpRoot "$($Run.Name).exit-code.txt"
        if (Test-Path -LiteralPath $resultPath) {
            $resultText = (Get-Content -LiteralPath $resultPath -Raw).Trim()
            $parsedExitCode = 0
            if ([int]::TryParse($resultText, [ref]$parsedExitCode)) {
                $exitCode = $parsedExitCode
            }
        }
    }
    if ($null -eq $exitCode -and $Run.Name -eq "local-gate-android") {
        $successMarker = Select-String -LiteralPath $Run.Stdout `
            -SimpleMatch "=== ANDROID BUILD SUCCEEDED ===" -Quiet
        $apk = Join-Path $root `
            "build-android\android-build\build\outputs\apk\debug\android-build-debug.apk"
        if ($successMarker -and (Test-Path -LiteralPath $apk)) { $exitCode = 0 }
    }
    if ($null -eq $exitCode -or $exitCode -ne 0) {
        throw "$($Run.Name) failed with exit code $exitCode."
    }
}

function Start-LoggedTestRun {
    param([string]$Python, [string[]]$Arguments, [string]$LogName)
    $runner = Join-Path $tmpRoot "local-gate-runner.ps1"
    $configPath = Join-Path $tmpRoot "$LogName.config.json"
    $resultPath = Join-Path $tmpRoot "$LogName.exit-code.txt"
    $runnerSource = @'
param([string]$ConfigPath)
$ErrorActionPreference = "Stop"
$config = Get-Content -LiteralPath $ConfigPath -Raw | ConvertFrom-Json
& $config.python @($config.arguments)
$code = $LASTEXITCODE
[IO.File]::WriteAllText($config.result, [string]$code, [Text.Encoding]::ASCII)
exit $code
'@
    Set-Content -LiteralPath $runner -Value $runnerSource -Encoding ascii
    [ordered]@{ python = $Python; arguments = $Arguments; result = $resultPath } |
        ConvertTo-Json -Compress | Set-Content -LiteralPath $configPath -Encoding ascii
    Remove-Item -LiteralPath $resultPath -Force -ErrorAction SilentlyContinue
    $powershell = (Get-Command powershell.exe -CommandType Application -ErrorAction Stop |
        Select-Object -First 1).Source
    return Start-LoggedProcess -FilePath $powershell -Arguments @(
        "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "`"$runner`"", "`"$configPath`""
    ) -LogName $LogName
}

function Invoke-LoggedTestRun {
    param([string]$Python, [string[]]$Arguments, [string]$LogName)
    $run = Start-LoggedTestRun -Python $Python -Arguments $Arguments -LogName $LogName
    Wait-LoggedProcess $run
    $resultPath = Join-Path $tmpRoot "$LogName.exit-code.txt"
    if (-not (Test-Path -LiteralPath $resultPath)) {
        throw "Test command did not write an exit-code result."
    }
    $exitCode = [int](Get-Content -LiteralPath $resultPath -Raw).Trim()
    if ($exitCode -ne 0) { throw "Test command failed with exit code $exitCode." }
}

Assert-CiLinuxBuildContract
Assert-CiTestEnvironment
$inputPython = (Get-Command py.exe -CommandType Application -ErrorAction Stop |
    Select-Object -First 1).Source
$supportedFormatsGenerator = Join-Path $root "tools\generate_supported_formats.py"
& $inputPython -3.12 $supportedFormatsGenerator --check
if ($LASTEXITCODE -ne 0) { throw "Supported-format JSON and Markdown are out of sync." }
& $inputPython -3.12 (Join-Path $root "tests\check_test_inputs.py")
if ($LASTEXITCODE -ne 0) { throw "CI fixture inputs are not reproducible from the Git index." }

if ($Mode -eq "prepush") {
    Assert-WorkingTreeMatchesIndex
    $tree = Invoke-Git @("rev-parse", "HEAD^{tree}")
    if (-not (Test-Path $receipt) -or
        (Get-Content -LiteralPath $receipt -Raw).Trim() -ne $tree) {
        throw "HEAD has no successful local-gate receipt. Run the pre-commit gate first."
    }
    exit 0
}

Assert-WorkingTreeMatchesIndex
& git diff --cached --check
if ($LASTEXITCODE -ne 0) { throw "Staged diff has whitespace errors." }
New-Item -ItemType Directory -Path $tmpRoot -Force | Out-Null
$tree = Invoke-Git @("write-tree")
if ($Mode -eq "precommit" -and (Test-Path $receipt) -and
    (Get-Content -LiteralPath $receipt -Raw).Trim() -eq $tree) {
    Write-Output "Local gate already passed for staged tree $tree."
    exit 0
}
if ((Get-TempBytes) -ge $limitBytes) { throw "tmp is already at its 10 GB limit." }

$env:PEARE_NO_PAUSE = "1"
$env:PEARE_EXTERNAL_ORACLES = "0"
$qtWindows = "C:\Qt\5.15.2\msvc2019_64"
$qmakeWindows = Join-Path $qtWindows "bin\qmake.exe"
if (-not (Test-Path $qmakeWindows)) { throw "Qt 5.15.2 MSVC kit is missing: $qtWindows" }
$qtWindowsVersion = & $qmakeWindows -query QT_VERSION
if ($LASTEXITCODE -ne 0 -or $qtWindowsVersion.Trim() -ne "5.15.2") {
    throw "Windows build requires Qt 5.15.2. Found: $qtWindowsVersion"
}
$cmake = Get-Command cmake.exe -ErrorAction Stop
$ninja = Get-Command ninja.exe -ErrorAction Stop
$cmakeVersion = (& $cmake.Source --version | Select-Object -First 1) -replace '^cmake version ', ''
$ninjaVersion = (& $ninja.Source --version | Select-Object -First 1).Trim()
if ([version]$cmakeVersion -lt [version]'3.22' -or
    [version]$cmakeVersion -ge [version]'5.0' -or
    [version]$ninjaVersion -lt [version]'1.10' -or
    [version]$ninjaVersion -ge [version]'2.0') {
    throw "Unsupported build tools. Required: CMake 3.22.x-4.x and Ninja 1.x. Found: $cmakeVersion, $ninjaVersion."
}

$androidSdk = Join-Path $env:LOCALAPPDATA "Android\Sdk"
$androidNdk = Join-Path $androidSdk "ndk\26.1.10909125"
$androidNdkProperties = Join-Path $androidNdk "source.properties"
if (-not (Test-Path $androidNdkProperties) -or
    -not (Select-String -LiteralPath $androidNdkProperties `
        -Pattern '^Pkg\.Revision\s*=\s*26\.1\.10909125\s*$' -Quiet)) {
    throw "Android CI NDK 26.1.10909125 is not installed."
}
$androidPlatform = Join-Path $androidSdk "platforms\android-34\android.jar"
if (-not (Test-Path $androidPlatform)) { throw "Android API 34 is not installed." }
$androidAapt = Join-Path $androidSdk "build-tools\34.0.0\aapt.exe"
if (-not (Test-Path $androidAapt)) { throw "Android Build Tools 34.0.0 are not installed." }
$qtAndroid = "C:\Qt\6.7.3\android_arm64_v8a"
if (-not (Test-Path (Join-Path $qtAndroid "bin\qt-cmake.bat"))) {
    throw "Qt 6.7.3 Android kit is missing: $qtAndroid"
}
$qtHostPath = $null
foreach ($kit in Get-ChildItem "C:\Qt\6.7.3" -Directory -ErrorAction SilentlyContinue) {
    $qmake = Join-Path $kit.FullName "bin\qmake.exe"
    if (-not (Test-Path $qmake) -or
        -not (Test-Path (Join-Path $kit.FullName "bin\moc.exe")) -or
        -not (Test-Path (Join-Path $kit.FullName "bin\androiddeployqt.exe"))) {
        continue
    }
    $version = & $qmake -query QT_VERSION
    if ($LASTEXITCODE -eq 0 -and $version.Trim() -eq "6.7.3") {
        $qtHostPath = $kit.FullName
        break
    }
}
if (-not $qtHostPath) {
    throw "Qt 6.7.3 desktop host tools are missing under C:\Qt\6.7.3."
}
$env:QT_HOST_PATH = $qtHostPath
$python = (Get-Command py.exe -CommandType Application -ErrorAction Stop |
    Select-Object -First 1).Source
$pythonVersion = & $python -3.12 --version
if ($LASTEXITCODE -ne 0 -or $pythonVersion -notmatch '^Python 3\.12\.') {
    throw "The test gate requires Python 3.12. Found: $pythonVersion"
}
$pythonExe = (& $python -3.12 -c "import sys; print(sys.executable)").Trim()
if ($LASTEXITCODE -ne 0 -or -not (Test-Path $pythonExe)) {
    throw "Could not resolve the Python 3.12 interpreter executable."
}
$xdistVersion = & $python -3.12 -c "import importlib.metadata; print(importlib.metadata.version('pytest-xdist'))" 2>$null
if ($LASTEXITCODE -ne 0 -or $xdistVersion.Trim() -ne "3.8.0") {
    throw "The test gate requires pytest-xdist 3.8.0. Found: $xdistVersion"
}
$gcc = Get-Command g++.exe -CommandType Application -ErrorAction SilentlyContinue |
    Select-Object -First 1
$gccPath = if ($gcc) { $gcc.Source } else { "C:\mingw64\bin\g++.exe" }
if (-not (Test-Path -LiteralPath $gccPath)) {
    throw "Native Windows GCC is required for the strict C++11 check."
}
$includeCaseCheck = Join-Path $root "tests\check_include_case.py"
& $python -3.12 $includeCaseCheck
if ($LASTEXITCODE -ne 0) { throw "Source-relative include case check failed." }
$jdk17 = Get-ChildItem "C:\Program Files\Eclipse Adoptium\jdk-17*" `
    -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
if (-not $jdk17 -or -not (Test-Path (Join-Path $jdk17.FullName "bin\java.exe"))) {
    throw "A local JDK 17 installation is required for the Android build."
}
$env:JAVA_HOME = $jdk17.FullName
$env:PATH = "$env:JAVA_HOME\bin;$env:PATH"
$jdkRelease = Join-Path $env:JAVA_HOME "release"
if (-not (Test-Path $jdkRelease) -or -not (Select-String -LiteralPath $jdkRelease `
        -Pattern '^JAVA_VERSION="17\.' -Quiet)) {
    throw "Android packaging requires JDK 17: $env:JAVA_HOME"
}
$windowsBuild = Join-Path $root "tools\build\build_windows.bat"
$hookPath = & git config --local --get core.hooksPath
if ($LASTEXITCODE -gt 1) { throw "Could not read the repository hook configuration." }
if ($LASTEXITCODE -eq 1 -or ($hookPath | Out-String).Trim() -ne ".githooks") {
    & git config --local core.hooksPath .githooks
    if ($LASTEXITCODE -ne 0) { throw "Could not enable the repository commit and push gates." }
}
$env:ANDROID_NDK_ROOT = $androidNdk
$env:ANDROID_SDK_ROOT = $androidSdk
$env:PEARE_ANDROID_PLATFORM = "android-34"
$previousReuseAndroidBuild = $env:PEARE_REUSE_ANDROID_BUILD
$env:PEARE_REUSE_ANDROID_BUILD = "1"
$androidBuild = Join-Path $root "tools\build\build_android.cmd"
$windowsCached = Test-PhaseCache "windows"
$androidCached = Test-PhaseCache "android"
$androidRun = $null
if (-not $windowsCached -and -not $androidCached) {
    $androidRun = Start-LoggedProcess -FilePath "cmd.exe" `
        -Arguments @("/d", "/c", "call `"$androidBuild`"") -LogName "local-gate-android"
}
try {
    if (-not $windowsCached) {
        $windowsLog = Join-Path $tmpRoot "local-gate-windows.log"
        $previousBuildLevel = $env:CMAKE_BUILD_PARALLEL_LEVEL
        $env:CMAKE_BUILD_PARALLEL_LEVEL = "6"
        try {
            & cmd.exe /d /c "call `"$windowsBuild`"" | Tee-Object -FilePath $windowsLog
            if ($LASTEXITCODE -ne 0) { throw "Official Windows build failed." }
        } finally {
            if ($null -eq $previousBuildLevel) { Remove-Item Env:CMAKE_BUILD_PARALLEL_LEVEL -ErrorAction SilentlyContinue }
            else { $env:CMAKE_BUILD_PARALLEL_LEVEL = $previousBuildLevel }
        }
        Save-PhaseCache "windows" $windowsLog
    }
    if (-not $androidCached) {
        if (-not $androidRun) {
            $androidRun = Start-LoggedProcess -FilePath "cmd.exe" `
                -Arguments @("/d", "/c", "call `"$androidBuild`"") -LogName "local-gate-android"
        }
        Wait-LoggedProcess $androidRun
        $androidLog = Join-Path $tmpRoot "local-gate-android.stdout.log"
        Save-PhaseCache "android" $androidLog
    }
} catch {
    Stop-LoggedProcess $androidRun
    throw
} finally {
    if ($null -eq $previousReuseAndroidBuild) {
        Remove-Item Env:PEARE_REUSE_ANDROID_BUILD -ErrorAction SilentlyContinue
    } else {
        $env:PEARE_REUSE_ANDROID_BUILD = $previousReuseAndroidBuild
    }
}

$windowsCache = Join-Path $root "build-windows\CMakeCache.txt"
if (-not (Select-String -LiteralPath $windowsCache -SimpleMatch `
        "PEARE_CXX_STANDARD:STRING=11" -Quiet)) {
    throw "Windows build cache does not select the required C++11 baseline."
}
foreach ($artifact in @(
    "Peare.exe", "PeareOpener.dll", "PeareDecoder.dll", "PeareWriter.dll",
    "test-plugins\platforms\qoffscreen.dll")) {
    if (-not (Test-Path (Join-Path $root "build-windows\Release\$artifact"))) {
        if ($artifact -notlike "test-plugins*" -or -not (Test-Path `
            (Join-Path $root "build-windows\$artifact"))) {
            throw "Windows build output is missing: $artifact"
        }
    }
}

$compileDatabase = Join-Path $tmpRoot "local-gate-compile-commands.json"
& $ninja.Source -C build-windows -f build-Release.ninja -t compdb |
    Set-Content -LiteralPath $compileDatabase -Encoding utf8
if ($LASTEXITCODE -ne 0) { throw "Could not export the Windows compile database." }
$apk = Join-Path $root `
    "build-android\android-build\build\outputs\apk\debug\android-build-debug.apk"
if (-not (Test-Path $apk)) { throw "Android APK is missing: $apk" }

Set-CiRuntimeEnvironment
$env:PEARE_ANDROID_APK = $null
$env:USERPROFILE = Join-Path $tmpRoot "local-gate-home"
New-Item -ItemType Directory -Path $env:USERPROFILE -Force | Out-Null
$env:PSModuleAnalysisCachePath = Join-Path $tmpRoot "powershell-module-analysis-cache"
$collection = Join-Path $tmpRoot "local-gate-collection.txt"
& $python -3.12 tests/run_tests.py --collect-only -q | Set-Content -LiteralPath $collection -Encoding utf8
if ($LASTEXITCODE -ne 0) { throw "Test collection failed." }
$cpp11Run = $null
$cpp11Cached = Test-PhaseCache "cpp11"
$testsCached = Test-PhaseCache "tests" $collection
if (-not $cpp11Cached) {
    $cpp11Run = Start-LoggedTestRun -Python $pythonExe -Arguments @(
        "tests/check_cpp11.py", "--compile-database", $compileDatabase,
        "--compiler", $gccPath, "--cache", (Join-Path $tmpRoot "local-gate-cpp11-units.json"),
        "--jobs", "4", "--report", (Join-Path $tmpRoot "local-gate-cpp11.json")
    ) -LogName "local-gate-cpp11"
}
if (-not $testsCached) {
    $junit = Join-Path $tmpRoot "local-gate-tests.xml"
    try {
        Invoke-LoggedTestRun -Python $pythonExe `
            -Arguments @("tests/run_tests.py", "-q", "--junitxml=$junit") -LogName "local-gate-tests"
        if ($cpp11Run) {
            Wait-LoggedProcess $cpp11Run
            $cpp11Result = Join-Path $tmpRoot "local-gate-cpp11.exit-code.txt"
            if (-not (Test-Path -LiteralPath $cpp11Result) -or
                (Get-Content -LiteralPath $cpp11Result -Raw).Trim() -ne "0") {
                throw "Strict C++11 check did not report success."
            }
            Save-PhaseCache "cpp11" (Join-Path $tmpRoot "local-gate-cpp11.json")
        }
        Save-PhaseCache "tests" $junit $collection
    } catch {
        Stop-LoggedProcess $cpp11Run
        throw
    }
} elseif ($cpp11Run) {
    Wait-LoggedProcess $cpp11Run
    $cpp11Result = Join-Path $tmpRoot "local-gate-cpp11.exit-code.txt"
    if (-not (Test-Path -LiteralPath $cpp11Result) -or
        (Get-Content -LiteralPath $cpp11Result -Raw).Trim() -ne "0") {
        throw "Strict C++11 check did not report success."
    }
    Save-PhaseCache "cpp11" (Join-Path $tmpRoot "local-gate-cpp11.json")
}
$env:PEARE_ANDROID_APK = $apk
if (-not (Test-PhaseCache "apk")) {
    $junit = Join-Path $tmpRoot "local-gate-android-package.xml"
    Invoke-LoggedTestRun -Python $pythonExe `
        -Arguments @("tests/run_tests.py", "-q", "tests/test_android_package.py", "--junitxml=$junit") `
        -LogName "local-gate-android-package"
    Save-PhaseCache "apk" $junit
}

if ((Get-TempBytes) + (Get-TestOutputBytes) -ge $limitBytes) {
    throw "Local gate output exceeded its 10 GB limit."
}
Assert-TestedTree -ExpectedTree $tree
Set-Content -LiteralPath $receipt -Value $tree -Encoding ascii
Write-Output "Local gate passed for tree $tree."

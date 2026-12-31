# Building Peare

Peare uses CMake. Use the repository scripts to build it.
The scripts select the toolchain, Qt version, target architecture, and deploy steps.

## Build matrix

| Target | Script | Qt | Compiler / toolchain | C++ mode | Default output |
|---|---|---|---|---|---|
| Linux x86-64 | `tools/build/build_linux.sh --arch x64` | Qt Base 5.15.2 | GCC + Ninja | C++11 | `build-linux-x64/Peare` |
| Linux ARM64 | `tools/build/build_linux.sh --arch arm64` | Qt Base 5.15.2 | AArch64 GNU cross-toolchain + Ninja | C++11 | `build-linux-arm64/Peare` |
| Windows x64 | `tools/build/build_windows.bat` | Qt 5.15.2 MSVC 2019 x64 | MSVC x64 + Ninja Multi-Config | C++11 | `build-windows\Release\Peare.exe` |
| Android ARM64 | `tools/build/build_android.cmd` | Qt 6.7.3 Android ARM64 by default | Android NDK + Ninja | CMake `AUTO` (C++17 with Qt 6) | `build-android\android-build` |

CMake selects Qt 5 for Windows and Linux, and Qt 6 for Android and macOS. The repository currently contains no macOS build script.

## Linux

The Linux workflow runs on Ubuntu 22.04 x86-64. It does not use Docker or Ubuntu's Qt 5.12 packages. When necessary, it builds Qt Base 5.15.2 from the official source archive.

### One-time host setup

```sh
chmod +x tools/build/setup_linux_host.sh tools/build/build_linux.sh cmake/linux/build_qt515.sh
./tools/build/setup_linux_host.sh
```

`tools/build/setup_linux_host.sh` enables Ubuntu's `universe` repository.
It installs native build tools, Ninja, CMake, and the AArch64 cross-compiler.
It also installs Qt development packages and tools for the ARM64 sysroot.

The scripts use these default locations:

```text
~/.local/opt/Qt/5.15.2/gcc_64
~/.local/opt/Qt/5.15.2/gcc_arm64
~/.local/opt/Qt/5.15.2/gcc_arm64_host
~/.cache/peare/sysroots/ubuntu-focal-arm64
~/.cache/peare/qt-5.15.2
```

The script builds the ARM64 sysroot from Ubuntu Focal ARM64 packages.
It does not install those packages on the host system.

### Native x86-64 build

```sh
./tools/build/build_linux.sh --arch x64 --clean
```

Run the resulting application after a successful native build:

```sh
./tools/build/build_linux.sh --arch x64 --clean --run
```

### ARM64 cross-build

```sh
./tools/build/build_linux.sh --arch arm64 --clean
```

This uses `cmake/toolchains/linux-arm64-gnu.cmake`, the ARM64 Qt libraries, and x86-64 host versions of Qt tools such as `moc`, `rcc`, `uic`, and `qmake`. The script verifies that the generated executable is an AArch64 ELF file. It does not emulate or run that executable on the x86-64 host.

### Build both Linux architectures

```sh
./tools/build/build_linux.sh --arch all --clean
```

`--run` can only be used with one architecture.

### Rebuild Qt

```sh
./tools/build/build_linux.sh --arch x64 --rebuild-qt
./tools/build/build_linux.sh --arch arm64 --rebuild-qt
```

The Qt source download is cached and its SHA-256 digest is checked before extraction.

### Linux options and environment variables

```text
--arch x64|arm64|all   target architecture; defaults to the host architecture
--clean                remove the selected Peare build directory first
--run                  run Peare after a successful single-architecture build
--rebuild-qt           force rebuilding the selected Qt installation

BUILD_TYPE             Release by default
JOBS                   Peare build parallelism; defaults to nproc
QT_BUILD_JOBS          Qt build parallelism
PEARE_QT_INSTALL_BASE  default: ~/.local/opt/Qt/5.15.2
QT5_ROOT_X64           existing Qt 5.15.2 x86-64 installation
QT5_ROOT_ARM64         existing Qt 5.15.2 ARM64 installation
QT5_HOST_ROOT_ARM64    x86-64 Qt host tools for the ARM64 build
PEARE_ARM64_SYSROOT    ARM64 Ubuntu Focal sysroot
```

Useful checks:

```sh
~/.local/opt/Qt/5.15.2/gcc_64/bin/qmake -v
file build-linux-x64/Peare
file build-linux-arm64/Peare
```

## Windows x64

The Windows build script enables the local Git hooks. The pre-commit hook runs
the Windows and Android builds, the Android package test, and the full Python
test suite. The pre-push hook requires a successful gate for the current tree.
The gate uses Python 3.12 and disables third-party command-line oracles, as CI
does. It also checks that the Linux and Windows CI test steps retain their
required library paths and headless Qt settings, and runs the Windows tests
with the Decoder DLL and offscreen platform configured. Run third-party
comparisons separately on the local machine. It also checks that the Linux CI
job still targets Ubuntu 22.04, Qt 5.15.2 with GCC, C++11, and the expected
build artifacts. Its Build step must contain only
`cmake --build build --config Release --parallel 2`.
The gate rejects unbounded builds, larger limits, extra commands, and native
`-j` overrides. Workflow checks run before receipt reuse and before each push.
This is a workflow-configuration check only; it does not run
or emulate a Linux build on Windows.

After the Windows build, the gate exports its Ninja compile database.
Native Windows GCC checks every first-party C++ source with `-std=c++11`,
`-pedantic-errors`, and `-fsyntax-only`. It retains each target's include paths
and definitions. It uses Qt's GCC configuration headers instead of the MSVC
configuration headers. This check does not link binaries or compile Linux code.
Shared sources are checked separately for each target's compiler command.
The check uses up to four compiler processes in the local gate. It caches each
source/target result only while the compiler identity, command, and content
hashes of every reported dependency (including system headers) remain unchanged.
It still emits and validates the complete source/target report on every run.
Vendored C headers use CMake system include paths; project C++ code retains
the strict diagnostics.
The gate requires `g++.exe` in `PATH` or at `C:\mingw64\bin\g++.exe`.
The gate requires all project inputs in the staged tree.
It rejects untracked files and changes to the staged tree during the checks.
Before any cached result, the gate checks that CI fixtures exist in the Git index.
The same check runs before pytest in `tests/run_tests.py`.
It rejects ignored fixtures, missing tracked inputs, and manifests or golden results without tracked sources.
The portable test suite uses a disposable user profile under `tmp/local-gate-home`.
This excludes private sample collections that CI does not contain.
Run those sample collections separately with the normal user profile.
The test runner uses pytest-xdist with load scheduling. Linux CI uses four
workers; Windows CI and the local gate use two.
The suite receives repository-relative library, executable, and offscreen-plugin
paths, as the Windows CI job does. The Qt SDK plugin path remains absolute.
Startup-icon tests also launch the executable with absolute and relative paths
from a different working directory.

Successful phases keep content fingerprints and evidence hashes under
`tmp/local-gate-cache`. The gate reuses matching builds, C++11 checks, tests,
and APK checks. Source, configuration, compiler, runtime, or evidence changes
invalidate the corresponding result. Test reuse also requires an unchanged
collection with complete recorded outcomes. Failed results never create entries.
When both build phases need work, Windows and Android builds run concurrently;
the Windows build is capped at six jobs and Android remains capped at two.
After the Windows build, the strict C++11 source/target matrix runs alongside
the complete Python suite. APK inspection follows both. Every phase is still
required, and the gate records a pass only after all required phases succeed.
Test fingerprints preserve path spelling. An absolute path cannot reuse a test
result recorded with a relative path, even when both paths identify the same file.
Gate-control changes alone do not invalidate native build or C++11 evidence.
Source, build-script, compiler, configuration, artifact, and evidence changes
still invalidate the corresponding native result.

Run the gate manually with:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build/verify_local.ps1
```

The test runner stores pytest output in ignored `tmp/test-output`. The gate stores
its logs and pass receipt in ignored `tmp`. It checks the combined logical
size of `tmp` and `tests/output` before, during, and after the run. The gate
stops a running phase when that total reaches 10,000,000,000 bytes. The Android
package test uses the same Gradle APK path that the Android CI job validates.

`tools/build/build_windows.bat` expects:

- Qt 5.15.2 MSVC 2019 x64 at `C:\Qt\5.15.2\msvc2019_64`.
- Visual Studio with the C++ x64 toolchain.
- CMake 3.22 or later and earlier than 5.0.
- Ninja 1.10 or later and earlier than 2.0 in `PATH`.
- CMake in `PATH`.
- `vswhere.exe` in the standard Visual Studio Installer location.

Run from a normal Command Prompt:

```bat
tools\build\build_windows.bat
```

The script locates Visual Studio and runs `vcvars64.bat` to set the MSVC environment. It configures `build-windows` with Ninja Multi-Config and builds `Release`.

The deployment omits ANGLE, software OpenGL, the D3D compiler, and Qt translation catalogs. Peare uses Qt Widgets and image readers. It does not use Qt OpenGL or Qt Quick. The deployment keeps the Windows platform plugin and image-format plugins.

The offscreen platform plugin is for GUI tests. The script stores it separately from the application runtime:

```text
build-windows\Release\Peare.exe
build-windows\test-plugins\platforms\qoffscreen.dll
```

To use a different Qt installation or build directory, edit `QT_ROOT` or `BUILD_DIR` near the beginning of `tools/build/build_windows.bat`.

## Android ARM64

`tools/build/build_android.cmd` builds on Windows with a Qt 6 Android kit. Its defaults are:

```text
Qt Android kit: C:\Qt\6.7.3\android_arm64_v8a
Build type:     Release
Build directory: build-android
ABI:            arm64-v8a
Android API:    android-34
```

Required components:

- A matching desktop Qt kit, used as `QT_HOST_PATH`.
- Android SDK with platform `android-34`.
- Android NDK. Use r26b (`26.1.10909125`) for the default Qt kit.
- JDK 17.
- Ninja in `PATH`.

Example:

```bat
set QT_HOST_PATH=C:\Qt\6.7.3\msvc2019_64
set ANDROID_SDK_ROOT=%LOCALAPPDATA%\Android\Sdk
set ANDROID_NDK_ROOT=%ANDROID_SDK_ROOT%\ndk\26.1.10909125
tools\build\build_android.cmd
```

The positional arguments are the Qt Android kit, build type, and build directory:

```bat
tools\build\build_android.cmd C:\Qt\6.7.3\android_arm64_v8a Release build-android
```

The script removes an existing Android build directory by default. Set the following to reuse it:

```bat
set PEARE_REUSE_ANDROID_BUILD=1
```

For a signed release package, set `PEARE_ANDROID_RELEASE=1` and provide the signing variables required by the script, including `QT_ANDROID_KEYSTORE_PATH` and `QT_ANDROID_KEYSTORE_ALIAS`.

## Direct CMake configuration

The scripts pass the project-specific cache variables below:

```text
PEARE_QT_MAJOR       AUTO, 5, or 6
PEARE_CXX_STANDARD   AUTO, 11, or 17
PEARE_QT_HOST_PATH   host Qt tools for a Qt 5 cross-build
```

Use the scripts unless another build system must integrate Peare.
The scripts check prerequisites and select or create the required Qt installation.
They also configure cross-compilation and deploy the application for each platform.

## Project root

CMake stops before compiler setup when it finds an unapproved file or directory in the project root.
Tracked root entries are approved. Build output directories named `build` or `build-*`, `tmp`, and `dist` are also approved.
Put samples in their documented fixture directories. Put generated files in an approved output directory.

## Installed targets

A desktop build produces the Peare application and three shared libraries:

```text
Peare
PeareOpener
PeareDecoder
PeareWriter
```

On Windows these are `Peare.exe`, `PeareOpener.dll`, `PeareDecoder.dll`, and `PeareWriter.dll`. Platform-specific library prefixes and suffixes are used elsewhere.

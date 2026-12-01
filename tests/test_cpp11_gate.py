from pathlib import Path
import os
import shutil
import subprocess

import pytest

from check_cpp11 import gcc_command, parse_dependencies, sha256_file, translation_units, valid_cached_unit


def test_gcc_check_uses_strict_cpp11_without_linking():
    command = gcc_command({"command": "cl.exe /nologo /TP /EHsc -c source.cpp"},
                          Path("source.cpp"), Path("g++.exe"))
    assert command == ["g++.exe", "-std=c++11", "-pedantic-errors", "-fsyntax-only", "source.cpp"]


def test_gcc_check_preserves_definitions_and_excludes_msvc_configuration():
    command = gcc_command({"command": r'cl.exe -DPEARE_OPENER_BUILD /DWIN32 /DNDEBUG -DCMAKE_INTDIR=\"Release\"'},
                          Path("source.cpp"), Path("g++.exe"))
    assert "-DPEARE_OPENER_BUILD" in command
    assert "-DWIN32" in command
    assert "-DNDEBUG" in command
    assert not any("CMAKE_INTDIR" in argument for argument in command)


def test_gcc_check_preserves_include_paths_with_spaces():
    command = gcc_command({"command": r'cl.exe -I"C:/source code/src" -external:I"C:/Qt kit/include" -external:IC:/Qt/mkspecs/win32-msvc'},
                          Path("source.cpp"), Path("g++.exe"))
    assert command[4:] == ["-I", "C:/source code/src", "-isystem", "C:/Qt kit/include",
                           "-isystem", "C:/Qt/mkspecs/win32-g++", "source.cpp"]


def test_gcc_check_does_not_parse_flags_inside_file_paths():
    command = gcc_command({"command": "cl.exe -IC:/Documents/Decoder -DREAL=1 C:/Documents/source-I.cpp"},
                          Path("source-I.cpp"), Path("g++.exe"))
    assert command[4:] == ["-I", "C:/Documents/Decoder", "-DREAL=1", "source-I.cpp"]


def test_gcc_check_covers_all_first_party_targets_once(tmp_path):
    paths = ["src/app/main.cpp", "src/opener/api/Api.cpp", "src/decoder/Decoder.cc",
             "src/writer/Writer.cxx", "src/third_party/library.cpp", "src/common/code.c",
             "build/generated.cpp", "src/app/main.cpp"]
    database = [{"directory": str(tmp_path), "file": str(Path(name)), "command": "cl.exe"}
                for name in paths]
    units = translation_units(database, tmp_path)
    assert len(units) == 4
    assert {path.relative_to(tmp_path).as_posix() for path, _ in units} == {
        "src/app/main.cpp", "src/opener/api/Api.cpp", "src/decoder/Decoder.cc", "src/writer/Writer.cxx"}


def test_gcc_check_keeps_each_target_for_shared_sources(tmp_path):
    database = [{"directory": str(tmp_path), "file": "src/common/Shared.cpp", "command": command}
                for command in ["cl.exe -DPEARE_OPENER_BUILD", "cl.exe -DPEARE_WRITER_BUILD"]]
    units = translation_units(database, tmp_path)
    assert len(units) == 2
    commands = {tuple(gcc_command(entry, source, "g++.exe")[4:-1])
                for (source, _), entry in units.items()}
    assert commands == {("-DPEARE_OPENER_BUILD",), ("-DPEARE_WRITER_BUILD",)}


def test_dependency_parser_handles_wrapped_rules_and_escaped_spaces(tmp_path):
    dependency = tmp_path / "compile.d"
    dependency.write_text(
        "target: \\\n C:/source/a.cpp C:/Qt/kit/Program\\ Files/header.h \\\n C:/Qt/include/header.h \\\n C:\\Users\\sysware\\source.cpp C:\\Qt\\kit\\Program\\ Files\\header.h\n",
        encoding="ascii",
    )
    assert parse_dependencies(dependency) == sorted({
        os.path.normcase(os.path.abspath("C:/source/a.cpp")),
        os.path.normcase(os.path.abspath("C:/Qt/kit/Program Files/header.h")),
        os.path.normcase(os.path.abspath("C:/Qt/include/header.h")),
        os.path.normcase(os.path.abspath(r"C:\Users\sysware\source.cpp")),
        os.path.normcase(os.path.abspath(r"C:\Qt\kit\Program Files\header.h")),
    })


def test_cpp11_unit_cache_invalidates_when_any_dependency_changes(tmp_path):
    header = tmp_path / "included header.h"
    header.write_text("int value;\n", encoding="ascii")
    path = str(header.resolve())
    command = ["g++.exe", "-std=c++11", "-pedantic-errors", "-fsyntax-only", "source.cpp"]
    toolchain = {"path": "g++.exe", "sha256": "compiler", "target": "x86_64-w64-mingw32", "version": "gcc"}
    row = {"command": command, "toolchain": toolchain,
           "dependencies": {path: sha256_file(path)}, "exit_code": 0}
    assert valid_cached_unit(row, command, toolchain, {})
    header.write_text("int changed;\n", encoding="ascii")
    assert not valid_cached_unit(row, command, toolchain, {})


@pytest.mark.parametrize("default_argument", [False, True])
def test_gcc_check_enforces_the_language_baseline(tmp_path, default_argument):
    compiler = shutil.which("g++.exe" if os.name == "nt" else "g++")
    if not compiler and os.name == "nt" and Path("C:/mingw64/bin/g++.exe").is_file():
        compiler = "C:/mingw64/bin/g++.exe"
    if not compiler:
        pytest.skip("Native GCC is not available")
    source = tmp_path / "language.cpp"
    parameter = "int value = 0" if default_argument else "int value"
    source.write_text(f"int main() {{ auto select = []({parameter}) {{ return value; }}; return select(0); }}\n",
                      encoding="ascii")
    result = subprocess.run(gcc_command({"command": "cl.exe"}, source, compiler),
                            capture_output=True, text=True, timeout=30, check=False)
    assert (result.returncode != 0) == default_argument, result.stdout + result.stderr

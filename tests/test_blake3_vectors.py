"""Check the native BLAKE3 implementation against official known answers."""

import os
from pathlib import Path
import shutil
import subprocess

import pytest


def test_blake3_known_answers(tmp_path):
    compiler = shutil.which("g++") or shutil.which("clang++")
    if not compiler:
        pytest.skip("A C++11 compiler is required for the native vector test")
    root = Path(__file__).resolve().parents[1]
    executable = tmp_path / ("blake3-vectors.exe" if os.name == "nt" else "blake3-vectors")
    subprocess.run([
        compiler, "-std=c++11", "-pedantic-errors", "-Wall", "-Wextra",
        str(root / "tests/native/blake3_vectors.cpp"),
        str(root / "src/opener/compression/Blake3.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)

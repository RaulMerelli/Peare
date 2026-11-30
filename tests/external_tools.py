"""Resolve optional local oracles without making CI results host-dependent."""

import os
from pathlib import Path
import shutil
import sys


def enabled():
    return os.environ.get("PEARE_EXTERNAL_ORACLES", "1").lower() not in {
        "0", "false", "no"}


def find(*names):
    if not enabled():
        return None
    for name in names:
        path = shutil.which(name)
        if path:
            return path
    return None


def tar_executable():
    if sys.platform == "win32":
        native = Path(os.environ.get("SystemRoot", "C:/Windows")) / "System32" / "tar.exe"
        return str(native) if native.is_file() else None
    return shutil.which("tar")

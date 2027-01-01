"""Run pytest with all generated files inside the ignored project output folder."""

import os
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "tmp" / "test-output"
OUTPUT.mkdir(parents=True, exist_ok=True)
os.environ["PYTHONPYCACHEPREFIX"] = str(OUTPUT / "pycache")
sys.pycache_prefix = str(OUTPUT / "pycache")
os.chdir(ROOT)

from check_test_inputs import main as check_test_inputs

if check_test_inputs():
    raise SystemExit(1)

import pytest


arguments = sys.argv[1:]
has_test_target = any(
    argument.endswith(".py") or "::" in argument
    for argument in arguments
)
if not has_test_target:
    arguments.insert(0, "tests")
workers = os.environ.get("PEARE_TEST_WORKERS")
if workers and "--collect-only" not in arguments:
    if not workers.isdecimal() or int(workers) < 1:
        raise SystemExit("PEARE_TEST_WORKERS must be a positive integer")
    arguments[:0] = ["-n", workers, "--dist=loadgroup"]
arguments[:0] = ["-c", "tests/pytest.ini"]
raise SystemExit(pytest.main(arguments))

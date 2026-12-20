"""Check DART decompression against the independent source disk hashes."""

import ctypes as C
import hashlib
import shutil
from pathlib import Path

import pytest

from peare_opener import _Context, _HANDLE

ROOT = Path(__file__).parent / "formats" / "dart" / "fixtures"
HASHES = {
    "Disk data": (819200, "408e90668aedf479c3ce5cd671e5277fc066be122be565b99d55557f4f54da01"),
    "Sector tags": (19200, "f9625fe45fe5317de5d9a5eaf2f7f5a026fd0e73bb42fe75f1e62d429ec862a7"),
}


@pytest.mark.parametrize("filename", ("random-fast.dart", "random-best.dart"))
def test_dart_data_and_tags(peare_lib, tmp_path, filename):
    renamed = tmp_path / "disk-without-extension"
    shutil.copyfile(ROOT / filename, renamed)
    opener = peare_lib.open_file(str(renamed))
    assert opener is not None
    with opener:
        assert opener.container_format() == "DART"
        found = set()
        for folder in range(opener.folder_count()):
            for index in range(opener.resource_count(folder)):
                handle = _HANDLE()
                assert opener._L.peare_opener_open_resource_at(opener._h, folder, index, C.byref(handle)) == 0
                ctx = _Context()
                try:
                    assert opener._L.peare_resource_get_context(handle, C.byref(ctx)) == 0
                    name = ctx.identifier_utf8.to_bytes().decode("utf-8")
                    size = int(ctx.data_size)
                    assert name in HASHES and name not in found
                    found.add(name)
                    expected_size, digest = HASHES[name]
                    assert size == expected_size
                    data = peare_lib.read_resource(handle, 0, size)
                    assert hashlib.sha256(data).hexdigest() == digest
                    if name == "Sector tags":
                        assert hashlib.sha256(data[:9600]).hexdigest() == (
                            "149aac44e4ab7e72a4de5988fa1beb3ea379c7724963288b297671235bf909f4"
                        )
                finally:
                    opener._L.peare_resource_context_free(C.byref(ctx))
                    opener._L.peare_resource_destroy(handle)
        assert found == set(HASHES)

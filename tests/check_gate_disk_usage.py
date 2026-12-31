"""Count logical bytes without descending into directory links or junctions."""

import os
import stat
import sys


def directory_bytes(paths):
    pending = list(paths)
    total = 0
    while pending:
        try:
            with os.scandir(pending.pop()) as entries:
                for entry in entries:
                    try:
                        info = entry.stat(follow_symlinks=False)
                    except FileNotFoundError:
                        continue
                    attributes = getattr(info, "st_file_attributes", 0)
                    if stat.S_ISDIR(info.st_mode):
                        if not attributes & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                            pending.append(entry.path)
                    elif not (stat.S_ISLNK(info.st_mode) and
                              attributes & stat.FILE_ATTRIBUTE_DIRECTORY):
                        total += info.st_size
        except FileNotFoundError:
            continue
    return total


if __name__ == "__main__":
    print(directory_bytes(sys.argv[1:]))

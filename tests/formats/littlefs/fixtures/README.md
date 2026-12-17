# LittleFS fixtures

`compact.lfs` and `split-1024.lfs` were created with the independent Windows release of
[`mklittlefs` 4.1.0](https://github.com/earlephilhower/mklittlefs/releases/tag/4.1.0),
using LittleFS 2.11.1 (disk format 2.1). All input content is from this project.

| Image | Settings | Input |
| --- | --- | --- |
| `compact.lfs` | `-b 4096 -p 256 -s 131072` | `README.md` as `readme.txt`, `docs/development/ADDING_OPENER.md` as `nested/guide.md`, and `tests/formats/tar/fixtures/docs.tar` as `nested/archive.tar` |
| `split-1024.lfs` | `-b 1024 -p 128 -s 524288` | Same files, plus 40 copies of `README.md` named `many/item-001.txt` through `many/item-040.txt` |
| `legacy-2.0.lfs` | `-b 4096 -p 256 -s 131072` | Same input as `compact.lfs`; created with [mklittlefs 3.2.0](https://github.com/earlephilhower/mklittlefs/releases/tag/3.2.0), which reports LittleFS 2.5.1 and writes disk format 2.0 |
| `updates.lfs` | 512-byte blocks, 512 blocks, 16-byte read/program, 64-byte cache | Created with [littlefs-python 0.19.2](https://github.com/jrast/littlefs-python): wrote, removed, renamed and replaced files; added an attribute and an empty file. `new/moved.txt` contains `docs/development/ADDING_OPENER.md`; `old/short.txt` contains `inline data`. |
| `rename-in-progress.lfs` | Same geometry as `updates.lfs` | Captured from the independent littlefs-python device context between the destination and source commits of a cross-directory rename. The library's mounted view contains only `new/moved.txt`, copied from `README.md`. |
| `erased-primary.lfs` | 4096-byte blocks, 64 blocks, 16-byte read/program, 256-byte cache | Captured from littlefs-python 0.19.2 while it erased the primary metadata block during repeated replacements. The library mounted the captured image and read `a.txt` as `revision 82`. |
| `unicode-1536.lfs` | 1536-byte blocks, 128 blocks, 16-byte read/program, 96-byte cache | Created with littlefs-python 0.19.2. `cafe` with an acute accent contains `lambda.txt` with a Greek lambda as its name and the bytes of `README.md`; `tiny.txt` contains `abc`. |
| `legacy-1.1.lfs` | `-b 4096 -w 256 -r 16 -s 131072` | Same input as `compact.lfs`, created with [hacperme/mklittlefs](https://github.com/hacperme/mklittlefs/tree/c929779d59e1f9200cbbd9f1ef18f483e45ba6ec) and LittleFS 1.7.2. |
| `legacy-1.1-split.lfs` | `-b 512 -w 16 -r 16 -s 1048576` | Same input as `split-1024.lfs`, created with the same LittleFS 1.7.2 tool. |
| `legacy-v1.0-tool.lfs` | `-b 4096 -w 256 -r 16 -s 131072` | Same input as `compact.lfs`, using the same tool built with the upstream [LittleFS v1.0](https://github.com/littlefs-project/littlefs/tree/v1.0). Its superblock type differs from later v1 releases. |

Creation used the Windows working-tree bytes of the Markdown inputs. The
fixtures retain those bytes regardless of checkout line endings. The test
records their SHA-256 hashes. Independent `mklittlefs` extraction confirmed
the file contents for the 1.0, 1.1 and 2.x fixtures.

`../containers/nested.tar` contains `compact.lfs` and `erased-primary.lfs`.
It was created from those files with Windows bsdtar 3.8.9 using `tar -cf`.

# 2IMG fixtures

These project-owned images were generated with
[CiderPress II 1.2.0](https://github.com/fadden/CiderPress2/releases/tag/v1.2.0).
The only input file was [HELLO.TXT](../../dc42/payloads/HELLO.TXT).
No system disk or third-party payload was used.

| File | Creation | SHA-256 |
| --- | --- | --- |
| dos.2mg | `cdi dos.2mg 140k dos`, then `add`; set comment, volume 42 and write protection | `9bcef60f32acf4f001203c5e31fb23aac77fccfe9c5a24dc7a825b70b9d10681` |
| prodos.2img | `cdi prodos.2img 800k prodos`, then `add`; set comment and creator data with the CiderPress II library | `df0d45b1a13a7fd2efcf84a22c1415e47c19c792486f9c285da252e91ba08bce` |
| nibble13.2mg | CiderPress II `TwoIMG.CreateNibbleImage` with its standard 13-sector codec; `copy-sectors` from a `35trk dos` image created as `.d13` with `HELLO.TXT` | `8330c875c71f8ce6fd77ad40d1601bb16288b5d754a8e6ccda1e6728ab915344` |
| nibble16.2mg | CiderPress II `TwoIMG.CreateNibbleImage` with its standard 16-sector codec; `copy-sectors` from dos.2mg | `0f0dc569837ddbaf46edc1468c7d5b1251e143d94522eb3b8f421c7c3226b2ed` |

CiderPress II `test` and `extract --raw` verified each filesystem.
The decoded nibble disks also match the complete independent sector images:
13-sector `b4f5cbef8b0eba602364b23a0b44275035c9520ec767b7e0c9d5dc391e3f8f99`
and 16-sector `61f911b03fd765f2cff90808e09537f430c26bec5164ec67befd09e02f2766f4`.
DOS files retain the sector padding returned by the independent tool.

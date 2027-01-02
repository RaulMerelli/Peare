# TIA Portal Project Samples

- `RuntimePersisteny_Demo_V17.zap17` is a public ZIP archive with a `.zap17`
  extension from the `WinCCUnifiedbyHecht/TIA_Project_RT_Persistency` GitHub repository.
  The local sample is kept outside this repository. Source:
  https://github.com/WinCCUnifiedbyHecht/TIA_Project_RT_Persistency/blob/main/RuntimePersisteny_Demo_V17.zap17
  SHA-256: `4a7f37a043f51c3378185334efb550af9963d4c41a1fcead8da899f9363e224f`.

The `.zap17` test checks the archive as a generic ZIP file. It does not test a
separate TIA format. Set `PEARE_TIA_ZAP_SAMPLE` to the local sample path to run
the ABI and GUI tests.

## V21 Project

- `v21/` is the project `Vyber_nejmene_dvou_ze_tri` created with TIA Portal
  V21. The sample is from the MIT-licensed repository
  [patriknike-dot/tia-portal-fbd-training-examples](https://github.com/patriknike-dot/tia-portal-fbd-training-examples),
  commit `b54e74a247c4047422bba96673600bf6f925beab`, archive
  `Vyber_nejmene_dvou_ze_tri_V21.zip`.
- Source archive SHA-256: `1c4ebc43ea4a8745e8572be10b54d887dc258c650408cdd9907a71025081915d`.
- Extracted with Peare from the source ZIP. The `.ap21` descriptor declares
  `ProjectCompatibilityVersion="21.0.0.0"`.
- The ABI test checks the project tree, file sizes, and SHA-256 hashes for
  payloads up to 64 MiB. No PLC logic execution or validation is performed.

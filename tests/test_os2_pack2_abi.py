"""Verify local fT19 and fT21 bundles against IBM UNPACK2 output hashes."""

import hashlib
import os
from pathlib import Path

import pytest


SAMPLE_ROOT = os.environ.get("PEARE_PACK2_PCDOS7_SAMPLES")
OS2_SAMPLE_ROOT = os.environ.get("PEARE_PACK2_OS2_SAMPLES")

# Input SHA-256, output count, and SHA-256 of sorted uppercase names and
# payload hashes from UNPACK2.EXE. No IBM files are distributed with Peare.
CASES = [
    ("disk2/BACKUP1", "315149c8c58f9a8bd9942f582f857e89b178cebac4692435ff52038e7fc1f585", 18, "3d8bde8c1ae512e6d10f6aa80b0dcf5121d24f7399cf77def3af735c22fba568"),
    ("disk2/DOS1", "823e5e995528f9da98a0ee6bc7b6a0a87d6dd4137949a33783bdf0146ec7be78", 20, "dfa297361508b0cf4458f45444b4a3863cd97a4e3f4d2cc1a40e12bf2c7f4e10"),
    ("disk2/DOS2", "ae01d28983d09f6e76dfe8bb77d8236de64d0c176e1616d0c2626dd9cb1161e9", 22, "95f017f0810a685f7f7cb8015ad8b4407b4688b437d145f4bedac82f51dc52c7"),
    ("disk2/PEN1", "4529825d52b095e726f20968478e45cc76a3093ec54d8fc929d47663da75ba70", 11, "8f1d5966d67cf18771a7b40e9210f06455200693dbb12503a1b5d91d94329023"),
    ("disk2/SHELL2", "61da578beddf392d31f929039dd2544a660d6d94dd4f9cc8bffd71bc40df1fbc", 4, "2aa1397b5dc40e5fdc424619dbb7f2fd515715946778605edb56020ead5a9fea"),
    ("disk2/WUNDEL", "b790bd170e1846016d0a0a5c8ce5ac86342853311ac6235e99dbe13590d1dc29", 6, "250d358210804d677d185b66fefd85cbd60794853fe7df175d0be7d3a0f00342"),
    ("disk3/AV2", "6787810684eb9703ab4b0a33c679eacc1e84139e39b849d71c9f4b0247d49e85", 15, "9979df38d5496717bec9833b4c1fa764d1026ba84276cd4e48e1e577cefa148c"),
    ("disk3/BACKUP2", "a722b0eecbf1640d6a0fb0ee44b500995096d6f39a4384a430b56832d3944755", 19, "2074cef657b30f30440b6ee3925faa8c7f6ff035b0604aaa4236a2990d29a25b"),
    ("disk3/SHELL1", "0da7cd86bca0f021997e3da47e230016b8fd36243e4f1b5ec9f65d93c5bdf3d0", 15, "8e73fea82f74f4ecce95b01877b4bbd213fac321218bc431f2d93c535f118ea4"),
    ("disk3/STAC2", "be0c123edb5999eb1eebf15d01b96f6fefe5c59b2a08c2439d69df9294396ffa", 21, "3cf0b224053f9c4f0f164250309eb02b882e004439995a81d91bf0503433d87e"),
    ("disk3/WBACKUP1", "d5063028805e108360b1c35814cc848a01900479a1e73cf6916a8b8d0fa7d7e8", 22, "bd90777c05bb362905eaf831d32b2ac9e3cc33cd7e9d2120b6a0fd877cad73c0"),
    ("disk4/DOS3", "000b61370dcee3b6a156db7a7b4d461f1d78014bb5e5203359985b375c4441f8", 21, "c32d1f2b7458878d5387292f3d70eedb5ef15eadfbe0c9df8e8d6d4253aeaca8"),
    ("disk4/PCM2", "d497e1d6be7f6639815085e5bb07814f7b641412becb3ae8b9e5552381b0d9cc", 13, "abb6f58c31323c020ecbca7359f531989e79bfce155e9416fa155ef873d867db"),
    ("disk4/PEN2", "31dc6450fd8a91222a573bf0bea027aacf5d11becfa7e13b5c3b1984e1941bfc", 13, "5b54cfc4f8ca2eaa5fa72b8fad0d274c3b72c93adf9dbf192b13615096f82a38"),
    ("disk4/STAC3", "6285d20f134d3adf6e32fccdb1de7b22e5836cacea214a4b7812ba21bde12d7a", 14, "63e01c55ed01d790053c9f3fcd2ebaf130b11b408523c75947b1e9c9c6a1fecb"),
    ("disk4/WBACKUP2", "02e607b941946b43608aa30e3ea62c144f19b82e46558af8ba3c8de5282c94a5", 26, "c865f5b70c2100c12b77b4c772043c2b637fc4b9e535fbb3b091d88c8d2bd022"),
    ("disk5/AV1", "57f5634706051117aa59e3524f5cb8dfcdde4e0eaa6d6fefd03c136a1419740c", 14, "9974ac0e2537082a8b06ffcf4b1c5225994dadf0c1025aacd7ae42b65856eff3"),
    ("disk5/DOS4", "487c7f05a94ba38308faacd095bfab98025646410a35ef288ca23cfb12d8c11f", 22, "b3cba5702c01304d9442dd4525b8bef6b0a8c3a44f63a245e4dee1f7e18cd82d"),
    ("disk5/REXX", "b7a4172b91b94103dc21c0dc27f322979e250558c233e94324b5784148d6874a", 26, "bc2fcf3014a6c6f6eb8772867f8eea7f6df15ecd07f30a4ccacc29cdfa39180f"),
    ("disk5/STAC1", "4d6ed4f8b5bf3c2daa36366c1b36b5290955e1049ad719ccbc3c32b21f58c42f", 18, "a13ae7f7e13fbc830f8f3978d6c9d7061d9bc967fd97b5f37d1ba76e11d5bb2d"),
    ("disk5/WBACKUP3", "0a1d897b86e439fe24b456e5c97d2e43a9cfa00ac857cf980a2963f5a62f1a44", 26, "86397424a6855b376efedba1e52f679b52e2733e3ebdc88e3b7458965b9e04c7"),
    ("disk5/WGRP", "383ff09fea5236a4c43c5f2fbc4a23a819dba5c184c017e6ca6b13a3d2072e7c", 7, "0bb0d0717509561ec07dd9dbe5bc9dbd2f5ed878b1c698591a10b125eb9b3457"),
]

FT19_CASES = [
    ("ATMFONTS.QLC", "20821ca91715e7f53af4bd82cbe75fdce44e497227ea44c1407609442eb1e624", 1, "b3140c02fbeea40cd01592220e11d0bdb8f7f1d25cec9d29bbc7f5e06b0fb092"),
    ("AUDIOWIN", "65052794b3cfc3ccf07baa5d8507bb04a754879d4004f9dd8a831169a16e142e", 8, "5f83f00482dfafa289e6060fb1cedb06613d182cab3c1496167731aff605d600"),
    ("BACKUP", "bcd61856f4bf910754719ae29439c911d149e70ffae9633e06b5dd455a884a51", 1, "93fb797436d50ed2624e95eee7b90ad0a07cc58ac999d65efb17dcade6fe9a31"),
    ("CMDREF", "a9850c20b5be5a3f66205dbbff5b17abdb33b031fa862c6335adee51911dfe43", 1, "93f607b19b04a35a2de5d9ad17010a7ae7f4613ee619ca4c19b645270fecb1e8"),
    ("BITMAP", "a849dcda3792b29b147471c9471d8f7c656364fa6df0b09bbf3a844bee428d84", 80, "b817ba4ba204cafcf88987f57c32982107e85e22b74be7aacfcd54472bca1215"),
]


def verify_bundle(peare_lib, sample, marker, source_hash, count, output_hash):
    data = sample.read_bytes()
    assert hashlib.sha256(data).hexdigest() == source_hash
    assert marker in data[:100]
    opener = peare_lib.open_file(str(sample))
    assert opener is not None, peare_lib.status_message(peare_lib.last_open_status)
    with opener:
        assert opener.container_format() == "OS2_PACK"
        rows = opener.normalized_tree(recurse_containers=False, include_resource_type=True)
    assert len(rows) == count
    assert all(row["resource_type"] == "OS2_PACK_FILE" for row in rows)
    members = sorted((row["path"].split("/")[-1].upper(), row["sha256"]) for row in rows)
    manifest = "".join(name + "\0" + digest + "\n" for name, digest in members)
    assert hashlib.sha256(manifest.encode("ascii")).hexdigest() == output_hash


@pytest.mark.skipif(not SAMPLE_ROOT, reason="Set PEARE_PACK2_PCDOS7_SAMPLES to the local PC DOS 7 bundle root")
@pytest.mark.parametrize("name,source_hash,count,output_hash", CASES, ids=[c[0] for c in CASES])
def test_ft21_matches_ibm_unpack2(peare_lib, name, source_hash, count, output_hash):
    verify_bundle(peare_lib, Path(SAMPLE_ROOT) / name, b"fT21", source_hash, count, output_hash)


@pytest.mark.skipif(not OS2_SAMPLE_ROOT, reason="Set PEARE_PACK2_OS2_SAMPLES to the local OS/2 bundle root")
@pytest.mark.parametrize("name,source_hash,count,output_hash", FT19_CASES, ids=[c[0] for c in FT19_CASES])
def test_ft19_matches_ibm_unpack2(peare_lib, name, source_hash, count, output_hash):
    verify_bundle(peare_lib, Path(OS2_SAMPLE_ROOT) / name, b"fT19", source_hash, count, output_hash)

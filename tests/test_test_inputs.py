from check_test_inputs import check_inputs


def payload(root):
    path = root / "tests/formats/text/fixtures/note.txt"
    path.parent.mkdir(parents=True)
    path.write_text("Test payload.\n", encoding="ascii")
    return path.relative_to(root).as_posix()


def test_untracked_fixture_blocks_the_gate(tmp_path):
    name = payload(tmp_path)
    assert check_inputs(tmp_path, set()) == [f"Fixture is not in the Git index: {name}"]
    assert check_inputs(tmp_path, {name}) == []


def test_missing_tracked_fixture_blocks_the_gate(tmp_path):
    name = "tests/formats/text/fixtures/note.txt"
    assert check_inputs(tmp_path, {name}) == [f"Tracked test input is missing: {name}"]


def test_golden_cannot_outlive_its_fixture(tmp_path):
    path = tmp_path / "tests/formats/text/expected/note.json"
    path.parent.mkdir(parents=True)
    path.write_text("{}", encoding="ascii")
    name = path.relative_to(tmp_path).as_posix()
    assert check_inputs(tmp_path, {name}) == [f"Golden result has no tracked fixture: {name}"]
    fixture = payload(tmp_path)
    assert check_inputs(tmp_path, {name, fixture}) == []


def test_manifest_requires_the_exact_tracked_source(tmp_path):
    path = tmp_path / "tests/formats/text/gui-preview-cases.json"
    path.parent.mkdir(parents=True)
    path.write_text('[{"source":"resources/Preview.png"}]', encoding="ascii")
    name = path.relative_to(tmp_path).as_posix()
    expected = f"Manifest source is not a tracked file: resources/Preview.png ({name})"
    assert expected in check_inputs(tmp_path, {name, "resources/preview.png"})


def test_existing_file_does_not_replace_index_membership(tmp_path):
    source = tmp_path / "resources/preview.txt"
    source.parent.mkdir()
    source.write_text("Test payload.\n", encoding="ascii")
    manifest = tmp_path / "tests/formats/text/gui-preview-cases.json"
    manifest.parent.mkdir(parents=True)
    manifest.write_text('[{"source":"resources/preview.txt"}]', encoding="ascii")
    names = {manifest.relative_to(tmp_path).as_posix()}
    assert check_inputs(tmp_path, names)
    assert check_inputs(tmp_path, names | {source.relative_to(tmp_path).as_posix()}) == []

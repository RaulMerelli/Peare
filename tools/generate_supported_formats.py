import argparse
import json
import re
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
DATA_DIR = ROOT / "docs" / "data" / "supported_formats"
TEMPLATE = ROOT / "docs" / "SUPPORTED_FORMATS.template.md"
OUTPUT = ROOT / "docs" / "SUPPORTED_FORMATS.md"
MARKER = re.compile(r"\{\{SUPPORTED_FORMATS_TABLE:([a-z0-9_]+)\}\}")


def load_tables():
    tables = {}
    for path in sorted(DATA_DIR.glob("*.json")):
        with path.open(encoding="utf-8") as source:
            table = json.load(source)
        table_id = table.get("id")
        if not isinstance(table_id, str) or not re.fullmatch(r"[a-z0-9_]+", table_id):
            raise ValueError(f"Invalid table id in {path.name}.")
        if table_id in tables or path.stem != table_id:
            raise ValueError(f"Duplicate or mismatched table id: {table_id}.")
        columns = table.get("columns")
        rows = table.get("rows")
        if not isinstance(columns, list) or not columns or not isinstance(rows, list):
            raise ValueError(f"Invalid columns or rows in {path.name}.")
        keys = []
        for column in columns:
            if not isinstance(column, dict):
                raise ValueError(f"Invalid column in {path.name}.")
            key = column.get("key")
            if (not isinstance(key, str) or not re.fullmatch(r"[a-z][a-z0-9_]*", key)
                    or not isinstance(column.get("label"), str)
                    or column.get("alignment") not in ("left", "center", "right")):
                raise ValueError(f"Invalid column definition in {path.name}.")
            keys.append(key)
        if len(set(keys)) != len(keys):
            raise ValueError(f"Duplicate column key in {path.name}.")
        for row in rows:
            if not isinstance(row, dict) or set(row) != set(keys):
                raise ValueError(f"Row keys do not match columns in {path.name}.")
            if any(not isinstance(row[key], str) for key in keys):
                raise ValueError(f"Non-string cell in {path.name}.")
        if not isinstance(table.get("title"), str) or not isinstance(table.get("section"), str):
            raise ValueError(f"Missing title or section in {path.name}.")
        tables[table_id] = table
    if not tables:
        raise ValueError(f"No table JSON files found in {DATA_DIR}.")
    return tables


def escape_cell(value):
    result = []
    in_code = False
    escaped = False
    for char in value:
        if char == "`" and not escaped:
            in_code = not in_code
        if char == "|" and not in_code and not escaped:
            result.append("\\")
        result.append(char)
        escaped = char == "\\" and not escaped
        if char != "\\":
            escaped = False
    return "".join(result)


def separator(alignment):
    return {"left": "---", "center": ":---:", "right": "---:"}[alignment]


def render_table(table):
    columns = table["columns"]
    labels = [escape_cell(column["label"]) for column in columns]
    rules = [separator(column["alignment"]) for column in columns]
    lines = ["| " + " | ".join(labels) + " |",
             "|" + "|".join(rules) + "|"]
    for row in table["rows"]:
        cells = [escape_cell(row[column["key"]]) for column in columns]
        lines.append("| " + " | ".join(cells) + " |")
    return "\n".join(lines)


def render_document():
    template = TEMPLATE.read_text(encoding="utf-8")
    tables = load_tables()
    markers = MARKER.findall(template)
    if len(markers) != len(set(markers)):
        raise ValueError("A table marker appears more than once in the template.")
    if set(markers) != set(tables):
        missing = sorted(set(markers) - set(tables))
        unused = sorted(set(tables) - set(markers))
        raise ValueError(f"Table marker mismatch; missing data={missing}, unused data={unused}.")
    rendered = MARKER.sub(lambda match: render_table(tables[match.group(1)]), template)
    return rendered.rstrip() + "\n"


def main():
    parser = argparse.ArgumentParser(description="Generate the supported-formats Markdown from JSON tables.")
    parser.add_argument("--check", action="store_true", help="Fail if the generated Markdown is stale.")
    args = parser.parse_args()
    try:
        rendered = render_document()
    except (OSError, ValueError, json.JSONDecodeError) as error:
        print(f"Supported-format generation failed: {error}", file=sys.stderr)
        return 1
    if args.check:
        if not OUTPUT.exists() or OUTPUT.read_text(encoding="utf-8") != rendered:
            print(f"{OUTPUT.relative_to(ROOT)} is stale; run this script to regenerate it.", file=sys.stderr)
            return 1
        print("Supported-format Markdown matches its JSON sources.")
        return 0
    OUTPUT.write_text(rendered, encoding="utf-8", newline="\n")
    print(f"Generated {OUTPUT.relative_to(ROOT)} from {len(load_tables())} JSON tables.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

# Supported Formats Data

Each JSON file contains one table from `SUPPORTED_FORMATS.md`. The JSON files
are the structured source for both the generated Markdown and the website.

Each file has an `id`, `section`, and `title`, a `columns` array, and a `rows`
array. Column definitions provide a stable `key`, display `label`, and Markdown
`alignment`. Each row is an object keyed by the column keys.

Run `python tools/generate_supported_formats.py` to regenerate the Markdown.
Run `python tools/generate_supported_formats.py --check` to verify it is current.

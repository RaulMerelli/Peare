# GUI icons

`icons.png` contains twenty GUI icons in five columns and four rows.
`GuiIcon` defines their row-major order, followed by the standalone Find icon.
`find.png` provides a search lens without a zoom symbol. Both images have alpha channels.
`icons.json` records source rectangles, standalone asset paths, and image dimensions.
The renderer uses these rectangles, not uniform grid cuts, to avoid clipping
the artwork or including parts of a neighboring icon.

The atlas was generated with OpenAI image generation for Peare, using only
the maintainer-supplied icons in `resources/filetypes` as style references.
Those original association icons are unchanged. File-type icons use the same
category definitions as the association dialog.

The standalone Find asset was generated with OpenAI image generation.
It uses the original archive and text icons as style references.
Its source rectangle includes the visible silhouette and a small transparent margin.
The original atlas remains unchanged. Search and image zoom use distinct assets.

The GUI uses these assets instead of platform toolbar and generic folder icons.
Icons contained in a file remain original content, not GUI artwork.

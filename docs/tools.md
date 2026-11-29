# Spellcross legacy research tools

Consolidated on 2026-11-29 from the former root folders `spell_decomp/`, `spell_extractfs/` and `spellcross-master-pytools/`. All archived tools now live in [spellcross-legacy-tools](../spellcross-legacy-tools/). They are independent research utilities, **not dependencies of the game, map editor, Asset Converter or release packaging**.

## Which tool should I use?

For normal asset browsing, FS/FSU/ISO extraction, LZ/LZ0 decoding, structured asset conversion and modern PAK export/validation use [Asset Converter](https://github.com/luboshorak/spellcross-asset-converter) (`external/asset-converter`). For map and unit editing use [Map Editor](https://github.com/luboshorak/spellcross-reloaded-editor) (`external/map-editor`). Original-format LZ encoding and FS archive writing exist in the editor's C++ `LZ_spell` and `FSarchive` libraries; this is not a promise of a standalone replacement GUI for the old packers.

## Setup

Python 3 with Tkinter (on Linux it may need a separate system package). Install only the dependencies needed for the chosen tool, or run from the repository root:

```sh
python -m pip install -r spellcross-legacy-tools/requirements.txt
```

Versions are not pinned or certified. Scripts are historical, reviewed statically, and not supported production tools. Work on copies of your own retail data, use a fresh output directory and do not process untrusted archives with the reference readers.

## Tool inventory

| Entry point (inside spellcross-legacy-tools) | Function | Requirements / limitations |
| --- | --- | --- |
| [binary/binary_inspector.py](../spellcross-legacy-tools/binary/binary_inspector.py) | Hex/entropy, magic bytes, raw geometry heuristics, ASCII-6 UI panels, image and XLSX reports | Tkinter, Pillow, openpyxl; heuristic guesses are not format proof |
| [strategy/strategic_level_inspector.py](../spellcross-legacy-tools/strategy/strategic_level_inspector.py) | LEVEL/HMLA/PAL/CLK inspection, territory IDs, masks, borders and fog compositing | Tkinter, Pillow, NumPy; use matched level resources |
| [strategy/territory_mapper.py](../spellcross-legacy-tools/strategy/territory_mapper.py) | Compare before/after screenshots for changed territory stripes; export mask, overlay and centroid | NumPy, OpenCV, Pillow; same crop/resolution; assumes changed red stripes |
| [ui/ui_composer.py](../spellcross-legacy-tools/ui/ui_composer.py) | Compose decoded UI layers on a 640×480 canvas, arrange positions, export PNG/SVG | Tkinter, Pillow; archived JSON layouts are historical, not live game UI |
| [ui/menu_hotspot_editor.py](../spellcross-legacy-tools/ui/menu_hotspot_editor.py) | Draw/edit main-menu click zones and save/load hotspot JSON | Tkinter, Pillow; research coordinates only |
| [graphics/image_to_palette.py](../spellcross-legacy-tools/graphics/image_to_palette.py) | Generate a 256-color, 768-byte RGB PAL from an image | Tkinter, Pillow; quantized palette, not necessarily original palette |
| [graphics/raw_image_converter.py](../spellcross-legacy-tools/graphics/raw_image_converter.py) | Manually decode 8-bit/packed-4 indexed RAW data, palette offsets, transparency, orientation and scaling | Pillow; use known dimensions/format or treat guesses as tentative |
| [graphics/raw_image_gui.py](../spellcross-legacy-tools/graphics/raw_image_gui.py) | Tkinter front end to the adjacent RAW converter | Tkinter, Pillow |
| [reference/unlz.py](../spellcross-legacy-tools/reference/unlz.py) | Independent Python LZW decompression reference | Standard library; limited validation; binary output on stdout |
| [reference/unfs.py](../spellcross-legacy-tools/reference/unfs.py) | Independent original FS index/extraction reference | Standard library, adjacent utils.py; assumes ordered offsets; trusted input only; may overwrite files |
| [reference/save_inspector.py](../spellcross-legacy-tools/reference/save_inspector.py) | Partial investigation of compressed original saves | Adjacent unlz.py and utils.py; explicitly unfinished; not a save converter or Reloaded save loader |
| [reference/utils.py](../spellcross-legacy-tools/reference/utils.py) | Shared CP852 and C-string decoding helper | Standard library; source attribution retained |

### Example commands

From the repository root:

```sh
python spellcross-legacy-tools/binary/binary_inspector.py
python spellcross-legacy-tools/strategy/strategic_level_inspector.py
python spellcross-legacy-tools/strategy/territory_mapper.py before.png after.png territory
python spellcross-legacy-tools/ui/ui_composer.py spellcross-legacy-tools/ui/reference/layouts/strategic-map.json
python spellcross-legacy-tools/ui/menu_hotspot_editor.py
python spellcross-legacy-tools/graphics/image_to_palette.py
python spellcross-legacy-tools/graphics/raw_image_converter.py --help
python spellcross-legacy-tools/graphics/raw_image_gui.py
python spellcross-legacy-tools/reference/save_inspector.py ORIGINAL.SAV
```

## Historical evidence and provenance

- `ui/reference/layouts/`: six renamed historical JSON compositions. Relative paths normalized to the archived graphics; the statistics draft retains its historical content rather than being misrepresented as a verified INFO screen.
- `ui/reference/graphics/`: pre-existing UI research PNGs and button states; `strategy/reference/`: pre-existing LEVEL/HMLA/CLK render evidence. These are historical references, not source-bundled runtime assets, and are not for inclusion in release packages. Original artwork rights remain with their holders.
- `notices/`: original unmodified Czech/English freeware notices for Stanislav Mašláň's retired FS extractor. The original executable is no longer tracked here. Source notices and attribution of retained scripts are preserved; see [licensing](legal/LICENSING.md) and [authors](legal/AUTHORS.md).
- Current in-game UI coordinate research remains in `spellcross-remaster-main/source/spellcross_ui_coordinate_catalog/`; range auditing remains in `spellcross-remaster-main/tools/audit_original_ranges.py`. They were not moved.

## Retired material

Removed all old EXE copies, PyInstaller recipes, obsolete FS/LZ binary-wrapper GUIs, machine-specific batch scripts, superseded inspector/RAW variants, prototype menu helper, basic mkimg and extension sorter. The Asset Converter now covers routine extraction/conversion; the original-format writing libraries are in Map Editor. A standalone FS/LZ packing GUI, extension-sort convenience and the old prototype's automatic patch-placement heuristic are not carried forward. The independent Python decoders and useful manual research workflows are retained instead.

All removed files and original names remain recoverable in the [pre-cleanup Git snapshot](https://github.com/luboshorak/spellcross-reloaded/tree/3c4dea3d21ff9534ddbbd3a63c62d9f8710f9ddb). No history rewrite. Archived scripts were not executed as part of this migration; no claim of Windows GUI compatibility or full build acceptance is made.

## Source migration inventory

| Original file | Archived file |
| --- | --- |
| `spell_extractfs/bin_inspector_ui_spellcross_v3_ascii6fix2.py` | `spellcross-legacy-tools/binary/binary_inspector.py` |
| `spell_extractfs/spellcross_level_tool_v5.py` | `spellcross-legacy-tools/strategy/strategic_level_inspector.py` |
| `spell_extractfs/bin_out/spell_ui_builder.py` | `spellcross-legacy-tools/ui/ui_composer.py` |
| `spellcross-master-pytools/spell_territory_mapper.py` | `spellcross-legacy-tools/strategy/territory_mapper.py` |
| `spellcross-master-pytools/rebuild_mainmenu.py` | `spellcross-legacy-tools/ui/menu_hotspot_editor.py` |
| `spellcross-master-pytools/png_to_pal.py` | `spellcross-legacy-tools/graphics/image_to_palette.py` |
| `spellcross-master-pytools/spell_rawimg_tool_v4.py` | `spellcross-legacy-tools/graphics/raw_image_converter.py` |
| `spellcross-master-pytools/unlz.py` | `spellcross-legacy-tools/reference/unlz.py` |
| `spellcross-master-pytools/unfs.py` | `spellcross-legacy-tools/reference/unfs.py` |
| `spellcross-master-pytools/unsave.py` | `spellcross-legacy-tools/reference/save_inspector.py` |
| `spellcross-master-pytools/utils.py` | `spellcross-legacy-tools/reference/utils.py` |
| `spellcross-master-pytools/spell_rawimg_gui_v4.py` | `spellcross-legacy-tools/graphics/raw_image_gui.py` |
| `spell_extractfs/ctime!cze.txt` | `spellcross-legacy-tools/notices/ctime!cze.txt` |
| `spell_extractfs/readme!eng.txt` | `spellcross-legacy-tools/notices/readme!eng.txt` |
| `spell_extractfs/bin_out/main_game_screens_exports/_BLANK.json` | `spellcross-legacy-tools/ui/reference/layouts/blank.json` |
| `spell_extractfs/bin_out/main_game_screens_exports/_BUY.json` | `spellcross-legacy-tools/ui/reference/layouts/purchase.json` |
| `spell_extractfs/bin_out/main_game_screens_exports/_HIERARCH.json` | `spellcross-legacy-tools/ui/reference/layouts/hierarchy.json` |
| `spell_extractfs/bin_out/main_game_screens_exports/_INFO.json` | `spellcross-legacy-tools/ui/reference/layouts/statistics-draft.json` |
| `spell_extractfs/bin_out/main_game_screens_exports/_MAP.json` | `spellcross-legacy-tools/ui/reference/layouts/strategic-map.json` |
| `spell_extractfs/bin_out/main_game_screens_exports/pokus_1.json` | `spellcross-legacy-tools/ui/reference/layouts/purchase-draft.json` |

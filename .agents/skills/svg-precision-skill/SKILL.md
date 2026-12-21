---
name: svg-precision-skill
description: Build, validate and compare SVG icons, diagrams and signage from structured JSON specifications.
---

# SVG artwork

For RelayCore visuals follow [art direction](../relaycore-art-direction/SKILL.md) and nearby typography, symbols and palette. Use [specification](references/spec.md) for the JSON structure and [recipes](references/recipes.md) for layout patterns. Set width, height and `viewBox` explicitly. Keep coordinates deterministic, geometry simple and effects testable. Preserve editable JSON and SVG.

Run [svg_cli.py](scripts/svg_cli.py) from a suitable Python environment. Use a separate task directory under `build/` for previews. See [Windows commands](references/windows.md) for dependencies.

- `build spec.json out.svg` and `validate out.svg` need only the standard library. Review warnings.
- `render out.svg preview.png` needs CairoSVG and native Cairo. Open the preview at consumer size. Check Cyrillic glyphs, long labels, thin strokes, clipping and alpha edges.
- `diff before.svg after.svg diff.png` also needs Pillow. Exit 0 means identical renders, 1 means changed pixels and 2 means an execution error.

For [player UI](../relaycore-rmlui/SKILL.md), the current loader accepts BMP. Convert the preview to a compatible straight-alpha BMP at the target resolution and verify transparency in game. For other consumers follow their actual format and [staging](../relaycore-assets/SKILL.md). Standalone SVG work ends with the requested artwork and checks. See [tool provenance](../MEDIA_SVG_SOURCES.md) for local changes.

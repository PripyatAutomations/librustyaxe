#!/usr/bin/env python3
"""Source contracts for PTT/PCM footer separation and inactive face styling."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
header = (root / "librustyui/gtk.patchbay.render.h").read_text()
impl = (root / "librustyui/gtk.patchbay.render-impl.h").read_text()

assert 'if (node->pcm_stats)' in header
assert 'RR_GTK_GRAPH_NODE_H + 32.' in header
assert 'node_h - (n->pcm_stats ? 55. : 16.)' in impl
assert 'cairo_set_source_rgba(cr, .92, .17, .22, .13);' in impl
assert 'n->stale      ? .30' in impl
assert 'n->stale      ? .13' in impl
print("PASS: PTT has a dedicated row and inactive faces have visible red tint")

# SPDX-License-Identifier: MPL-2.0
"""Center the SDK page hint in Compass only. Keep the SDK's damage tracking."""
from pathlib import Path
import sys

source = Path(sys.argv[1]).read_text(encoding="utf-8")
label = "label(screen, p.hint, s.fonts.line, c.muted, margin, hint_y, right - margin)"
original = f"if (!{label}) return -1;"
if source.count(original) != 1:
    sys.exit("SDK page renderer changed. Check the Compass hint layout.")
centered = f"""lv_obj_t* hint = {label};
    if (!hint) return -1;
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);"""
Path(sys.argv[2]).write_text(source.replace(original, centered), encoding="utf-8")

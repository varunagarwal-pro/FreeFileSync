#!/usr/bin/env python3
"""
Enterprise Fluent-2 HiDPI Icon Pack Generator for FreeFileSync (Zone 4 Overlay)
- Preserves exact pixel dimensions & filenames expected by wx+/image_resources.cpp
- Preserves country flags (flag_*.png), macos_full_access_*.png, and 1x1 notch.png
- Renders all ~165 UI, toolbar, category, sync-action, status, and theme icons
  using 4x supersampled anti-aliased vector geometry with Fluent 2 colors
- Verifies CRC32 of every entry in the output Icons.zip
"""

from __future__ import annotations

import io
import math
import os
import sys
import zipfile
import zlib
from pathlib import Path
from typing import Callable

from PIL import Image, ImageDraw

# Fluent 2 Semantic Palette
COBALT   = (0x0F, 0x6C, 0xBD, 255)   # Primary / Left-side
AZURE    = (0x38, 0x98, 0xEC, 255)   # Accent / Info
TEAL     = (0x0E, 0x9F, 0x6E, 255)   # Success / Right-side / Create
AMBER    = (0xD9, 0x77, 0x06, 255)   # Warning / Update
CRIMSON  = (0xDC, 0x26, 0x26, 255)   # Error / Delete / Conflict
SLATE    = (0x47, 0x55, 0x69, 255)   # Neutral dark stroke
MUTED    = (0x94, 0xA3, 0xB8, 255)   # Muted / Disabled / Equal
WHITE    = (0xFF, 0xFF, 0xFF, 255)
DARK_BG  = (0x1B, 0x1E, 0x26, 255)
LIGHT_BG = (0xF3, 0xF5, 0xF8, 255)
INDIGO   = (0x4F, 0x46, 0xE5, 255)


def ss_canvas(w: int, h: int, scale: int = 4) -> tuple[Image.Image, ImageDraw.ImageDraw, int, int, int]:
    W, H = w * scale, h * scale
    img = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    return img, draw, W, H, scale


def finish(img: Image.Image, w: int, h: int) -> bytes:
    out = img.resize((w, h), Image.Resampling.LANCZOS)
    buf = io.BytesIO()
    out.save(buf, format="PNG", optimize=True)
    return buf.getvalue()


def draw_rounded_badge(draw: ImageDraw.ImageDraw, W: int, H: int, pad: float, r: float, fill, outline=None, ow: int = 0):
    draw.rounded_rectangle([pad, pad, W - pad, H - pad], radius=r, fill=fill, outline=outline, width=ow)


def draw_arrow(draw: ImageDraw.ImageDraw, x1: float, y1: float, x2: float, y2: float, color, width: int, head: float):
    draw.line([(x1, y1), (x2, y2)], fill=color, width=width)
    ang = math.atan2(y2 - y1, x2 - x1)
    p1 = (x2 - head * math.cos(ang - math.pi / 6), y2 - head * math.sin(ang - math.pi / 6))
    p2 = (x2 - head * math.cos(ang + math.pi / 6), y2 - head * math.sin(ang + math.pi / 6))
    draw.polygon([(x2, y2), p1, p2], fill=color)


def draw_plus(draw: ImageDraw.ImageDraw, cx: float, cy: float, r: float, color, w: int):
    draw.line([(cx - r, cy), (cx + r, cy)], fill=color, width=w)
    draw.line([(cx, cy - r), (cx, cy + r)], fill=color, width=w)


def draw_minus(draw: ImageDraw.ImageDraw, cx: float, cy: float, r: float, color, w: int):
    draw.line([(cx - r, cy), (cx + r, cy)], fill=color, width=w)


def draw_cross(draw: ImageDraw.ImageDraw, cx: float, cy: float, r: float, color, w: int):
    draw.line([(cx - r, cy - r), (cx + r, cy + r)], fill=color, width=w)
    draw.line([(cx - r, cy + r), (cx + r, cy - r)], fill=color, width=w)


def draw_check(draw: ImageDraw.ImageDraw, cx: float, cy: float, r: float, color, w: int):
    pts = [(cx - r * 0.8, cy + r * 0.05), (cx - r * 0.2, cy + r * 0.65), (cx + r * 0.85, cy - r * 0.55)]
    draw.line(pts, fill=color, width=w, joint="curve")


def draw_folder(draw: ImageDraw.ImageDraw, W: int, H: int, s: int, fill, accent=None):
    p = max(2, int(min(W, H) * 0.12))
    tab_w = (W - 2 * p) * 0.42
    tab_h = (H - 2 * p) * 0.18
    top_y = p + tab_h * 0.55
    draw.rounded_rectangle([p, p, p + tab_w, top_y + tab_h], radius=max(2, s * 2), fill=accent or fill)
    draw.rounded_rectangle([p, top_y, W - p, H - p], radius=max(2, s * 3), fill=fill)


def render_icon(name: str, w: int, h: int) -> bytes:
    img, draw, W, H, s = ss_canvas(w, h)
    sw = max(2, int(min(W, H) * 0.085))
    cx, cy = W / 2.0, H / 2.0
    m = min(W, H)

    # 1. App Logos & Headers
    if name in ("FreeFileSync.png", "RealTimeSync.png"):
        bg = COBALT if "FreeFileSync" in name else TEAL
        draw_rounded_badge(draw, W, H, m * 0.06, m * 0.22, bg)
        draw_arrow(draw, W * 0.22, H * 0.36, W * 0.78, H * 0.36, WHITE, int(m * 0.09), m * 0.18)
        draw_arrow(draw, W * 0.78, H * 0.64, W * 0.22, H * 0.64, (210, 235, 255, 255), int(m * 0.09), m * 0.18)
        return finish(img, w, h)

    if name.startswith("ffs-header-"):
        is_dark = "dark" in name
        bg = DARK_BG if is_dark else WHITE
        fg = WHITE if is_dark else SLATE
        draw.rectangle([0, 0, W, H], fill=bg)
        draw_rounded_badge(draw, H, H, H * 0.16, H * 0.20, COBALT)
        draw_arrow(draw, H * 0.28, H * 0.38, H * 0.72, H * 0.38, WHITE, max(2, int(H * 0.08)), H * 0.14)
        draw_arrow(draw, H * 0.72, H * 0.62, H * 0.28, H * 0.62, (190, 225, 255, 255), max(2, int(H * 0.08)), H * 0.14)
        draw.rounded_rectangle([H * 1.12, H * 0.32, W * 0.88, H * 0.48], radius=H * 0.08, fill=fg)
        draw.rounded_rectangle([H * 1.12, H * 0.58, W * 0.62, H * 0.68], radius=H * 0.05, fill=MUTED)
        return finish(img, w, h)

    if name.startswith("ffs-logo-"):
        is_dark = "dark" in name
        bg = DARK_BG if is_dark else LIGHT_BG
        draw.rectangle([0, 0, W, H], fill=bg)
        bx, by, bw = W * 0.15, H * 0.25, W * 0.70
        draw.rounded_rectangle([bx, by, bx + bw, by + bw], radius=bw * 0.22, fill=COBALT)
        draw_arrow(draw, bx + bw * 0.2, by + bw * 0.36, bx + bw * 0.8, by + bw * 0.36, WHITE, int(bw * 0.09), bw * 0.18)
        draw_arrow(draw, bx + bw * 0.8, by + bw * 0.64, bx + bw * 0.2, by + bw * 0.64, (200, 230, 255, 255), int(bw * 0.09), bw * 0.18)
        return finish(img, w, h)

    # 2. Checkboxes & Tree Nodes & Sort Arrows
    if name.startswith("checkbox_"):
        checked = "true" in name
        hover = "hover" in name
        border = COBALT if (checked or hover) else MUTED
        fill = COBALT if checked else (WHITE if not hover else (235, 244, 255, 255))
        draw_rounded_badge(draw, W, H, m * 0.08, m * 0.22, fill, outline=border, ow=max(2, int(m * 0.10)))
        if checked:
            draw_check(draw, cx, cy, m * 0.30, WHITE, max(2, int(m * 0.13)))
        return finish(img, w, h)

    if name.startswith("node_"):
        expanded = "expanded" in name
        hover = "hover" in name
        col = COBALT if hover else SLATE
        if expanded:
            pts = [(W * 0.22, H * 0.32), (W * 0.78, H * 0.32), (W * 0.50, H * 0.72)]
        else:
            pts = [(W * 0.32, H * 0.22), (W * 0.72, H * 0.50), (W * 0.32, H * 0.78)]
        draw.polygon(pts, fill=col)
        return finish(img, w, h)

    if name == "sort_ascending.png":
        draw.polygon([(W * 0.15, H * 0.78), (W * 0.85, H * 0.78), (W * 0.50, H * 0.20)], fill=COBALT)
        return finish(img, w, h)

    if name == "sort_descending.png":
        draw.polygon([(W * 0.15, H * 0.22), (W * 0.85, H * 0.22), (W * 0.50, H * 0.80)], fill=COBALT)
        return finish(img, w, h)

    if name == "button_arrow_right.png":
        draw.polygon([(W * 0.28, H * 0.18), (W * 0.76, H * 0.50), (W * 0.28, H * 0.82)], fill=SLATE)
        return finish(img, w, h)

    if name == "close_panel.png":
        draw_cross(draw, cx, cy, m * 0.26, SLATE, max(2, int(m * 0.12)))
        return finish(img, w, h)

    # 3. Sync Categories (cat_*) & Sync Operations (so_*)
    if name.startswith("cat_") or name.startswith("so_"):
        if "conflict" in name:
            draw.polygon([(cx, m * 0.10), (W - m * 0.10, H - m * 0.12), (m * 0.10, H - m * 0.12)], fill=CRIMSON)
            draw.rectangle([cx - sw * 0.45, H * 0.38, cx + sw * 0.45, H * 0.64], fill=WHITE)
            draw.ellipse([cx - sw * 0.45, H * 0.71, cx + sw * 0.45, H * 0.82], fill=WHITE)
        elif "equal" in name or "so_none" in name:
            draw_rounded_badge(draw, W, H, m * 0.14, m * 0.24, (226, 232, 240, 255), outline=MUTED, ow=max(2, sw // 2))
            draw.line([(W * 0.30, H * 0.40), (W * 0.70, H * 0.40)], fill=SLATE, width=sw)
            draw.line([(W * 0.30, H * 0.60), (W * 0.70, H * 0.60)], fill=SLATE, width=sw)
        elif "excluded" in name:
            draw_rounded_badge(draw, W, H, m * 0.14, m * 0.24, (241, 245, 249, 255), outline=MUTED, ow=max(2, sw // 2))
            draw_cross(draw, cx, cy, m * 0.22, MUTED, sw)
        elif "different" in name:
            draw_rounded_badge(draw, W, H, m * 0.12, m * 0.24, AMBER)
            draw.line([(W * 0.28, H * 0.40), (W * 0.72, H * 0.40)], fill=WHITE, width=sw)
            draw.line([(W * 0.28, H * 0.60), (W * 0.72, H * 0.60)], fill=WHITE, width=sw)
            draw.line([(W * 0.36, H * 0.74), (W * 0.64, H * 0.26)], fill=WHITE, width=sw)
        elif "delete" in name:
            col = CRIMSON
            draw_rounded_badge(draw, W, H, m * 0.12, m * 0.24, col)
            draw_minus(draw, cx, cy, m * 0.24, WHITE, max(2, int(m * 0.13)))
        elif "create" in name or "left_only" in name or "right_only" in name:
            is_left = "left" in name
            col = COBALT if is_left else TEAL
            draw_rounded_badge(draw, W, H, m * 0.12, m * 0.24, col)
            draw_plus(draw, cx, cy, m * 0.23, WHITE, max(2, int(m * 0.12)))
        elif "move" in name:
            is_right = "right" in name
            col = INDIGO if "source" in name else (COBALT if not is_right else TEAL)
            draw_rounded_badge(draw, W, H, m * 0.12, m * 0.24, col)
            if is_right:
                draw_arrow(draw, W * 0.24, cy, W * 0.76, cy, WHITE, sw, m * 0.20)
            else:
                draw_arrow(draw, W * 0.76, cy, W * 0.24, cy, WHITE, sw, m * 0.20)
        else:  # update / newer
            is_right = "right" in name
            col = TEAL if is_right else COBALT
            draw_rounded_badge(draw, W, H, m * 0.12, m * 0.24, col)
            if is_right:
                draw_arrow(draw, W * 0.26, cy, W * 0.76, cy, WHITE, sw, m * 0.20)
            else:
                draw_arrow(draw, W * 0.74, cy, W * 0.24, cy, WHITE, sw, m * 0.20)
        return finish(img, w, h)

    # 4. File / Item Actions
    if name.startswith("file_plus_"):
        draw_rounded_badge(draw, W, H, m * 0.10, m * 0.18, TEAL)
        draw_plus(draw, cx, cy, m * 0.24, WHITE, max(2, int(m * 0.12)))
        return finish(img, w, h)
    if name.startswith("file_minus_"):
        draw_rounded_badge(draw, W, H, m * 0.10, m * 0.18, CRIMSON)
        draw_minus(draw, cx, cy, m * 0.24, WHITE, max(2, int(m * 0.12)))
        return finish(img, w, h)
    if name.startswith("file_link_"):
        draw_rounded_badge(draw, W, H, m * 0.10, m * 0.18, AZURE)
        draw_arrow(draw, W * 0.26, H * 0.70, W * 0.74, H * 0.28, WHITE, sw, m * 0.20)
        return finish(img, w, h)

    # 5. Status / Message Badges
    if name in ("msg_success.png", "result_success.png"):
        draw.ellipse([m * 0.08, m * 0.08, W - m * 0.08, H - m * 0.08], fill=TEAL)
        draw_check(draw, cx, cy, m * 0.26, WHITE, max(2, int(m * 0.11)))
        return finish(img, w, h)
    if name in ("msg_error.png", "result_error.png"):
        draw.ellipse([m * 0.08, m * 0.08, W - m * 0.08, H - m * 0.08], fill=CRIMSON)
        draw_cross(draw, cx, cy, m * 0.22, WHITE, max(2, int(m * 0.11)))
        return finish(img, w, h)
    if name in ("msg_warning.png", "result_warning.png"):
        draw.polygon([(cx, m * 0.08), (W - m * 0.08, H - m * 0.10), (m * 0.08, H - m * 0.10)], fill=AMBER)
        draw.rectangle([cx - sw * 0.45, H * 0.36, cx + sw * 0.45, H * 0.64], fill=WHITE)
        draw.ellipse([cx - sw * 0.45, H * 0.71, cx + sw * 0.45, H * 0.82], fill=WHITE)
        return finish(img, w, h)
    if name in ("msg_info.png", "about.png", "help.png"):
        draw.ellipse([m * 0.08, m * 0.08, W - m * 0.08, H - m * 0.08], fill=COBALT)
        draw.ellipse([cx - sw * 0.5, H * 0.24, cx + sw * 0.5, H * 0.35], fill=WHITE)
        draw.rectangle([cx - sw * 0.45, H * 0.44, cx + sw * 0.45, H * 0.76], fill=WHITE)
        return finish(img, w, h)

    # 6. Theme Icons
    if name == "theme-dark.png":
        draw_rounded_badge(draw, W, H, m * 0.08, m * 0.22, DARK_BG, outline=MUTED, ow=max(2, s))
        draw.ellipse([W * 0.26, H * 0.24, W * 0.74, H * 0.72], fill=AZURE)
        draw.ellipse([W * 0.40, H * 0.20, W * 0.82, H * 0.62], fill=DARK_BG)
        return finish(img, w, h)
    if name == "theme-light.png":
        draw_rounded_badge(draw, W, H, m * 0.08, m * 0.22, WHITE, outline=MUTED, ow=max(2, s))
        draw.ellipse([W * 0.30, H * 0.30, W * 0.70, H * 0.70], fill=AMBER)
        return finish(img, w, h)
    if name == "theme-default.png":
        draw_rounded_badge(draw, W, H, m * 0.08, m * 0.22, LIGHT_BG, outline=COBALT, ow=max(2, s))
        draw.pieslice([W * 0.22, H * 0.22, W * 0.78, H * 0.78], 90, 270, fill=DARK_BG)
        draw.pieslice([W * 0.22, H * 0.22, W * 0.78, H * 0.78], 270, 90, fill=COBALT)
        return finish(img, w, h)

    # 7. Sync Variant Mini Icons
    if name == "sync_twoway.png":
        draw_arrow(draw, W * 0.10, H * 0.30, W * 0.90, H * 0.30, COBALT, max(2, s), m * 0.30)
        draw_arrow(draw, W * 0.90, H * 0.72, W * 0.10, H * 0.72, TEAL, max(2, s), m * 0.30)
        return finish(img, w, h)
    if name == "sync_mirror.png":
        draw_arrow(draw, W * 0.10, cy, W * 0.90, cy, COBALT, max(2, int(s * 1.3)), m * 0.34)
        return finish(img, w, h)
    if name == "sync_update.png":
        draw_arrow(draw, W * 0.12, cy, W * 0.88, cy, TEAL, max(2, int(s * 1.3)), m * 0.36)
        return finish(img, w, h)
    if name == "sync_custom.png":
        draw_rounded_badge(draw, W, H, m * 0.10, m * 0.25, INDIGO)
        draw.ellipse([cx - m * 0.15, cy - m * 0.15, cx + m * 0.15, cy + m * 0.15], fill=WHITE)
        return finish(img, w, h)

    # 8. Core Toolbar & Action Icons (Compare, Sync, Folders, Cloud, Settings, Delete, etc.)
    if name in ("compare.png", "options_compare.png", "status_binary_compare.png", "status_scanning.png"):
        draw_rounded_badge(draw, W, H, m * 0.10, m * 0.22, COBALT)
        draw.ellipse([W * 0.26, H * 0.26, W * 0.64, H * 0.64], outline=WHITE, width=sw)
        draw.line([(W * 0.58, H * 0.58), (W * 0.78, H * 0.78)], fill=WHITE, width=max(2, int(sw * 1.2)))
        return finish(img, w, h)

    if name in ("start_sync.png", "start_sync_selection.png", "options_sync.png", "status_syncing.png", "start_rts.png"):
        draw_rounded_badge(draw, W, H, m * 0.08, m * 0.24, TEAL)
        draw.polygon([(W * 0.36, H * 0.26), (W * 0.76, H * 0.50), (W * 0.36, H * 0.74)], fill=WHITE)
        return finish(img, w, h)

    if name == "status_pause.png":
        draw_rounded_badge(draw, W, H, m * 0.08, m * 0.24, AMBER)
        draw.rectangle([W * 0.32, H * 0.28, W * 0.44, H * 0.72], fill=WHITE)
        draw.rectangle([W * 0.56, H * 0.28, W * 0.68, H * 0.72], fill=WHITE)
        return finish(img, w, h)

    if "cloud" in name or name in ("google_drive.png", "internet.png", "server.png"):
        col = AZURE if "cloud" in name or "internet" in name else INDIGO
        draw.ellipse([W * 0.14, H * 0.36, W * 0.52, H * 0.78], fill=col)
        draw.ellipse([W * 0.34, H * 0.20, W * 0.72, H * 0.68], fill=col)
        draw.ellipse([W * 0.52, H * 0.36, W * 0.88, H * 0.78], fill=col)
        draw.rectangle([W * 0.30, H * 0.52, W * 0.72, H * 0.78], fill=col)
        return finish(img, w, h)

    if name in ("root_folder.png", "file_manager.png", "cfg_load.png", "drive.png"):
        draw_folder(draw, W, H, s, COBALT, AZURE)
        return finish(img, w, h)

    if "delete_permanently" in name or "item_remove" in name or "error_ignore" in name:
        col = MUTED if "inactive" in name else CRIMSON
        draw_rounded_badge(draw, W, H, m * 0.12, m * 0.22, col)
        draw_cross(draw, cx, cy, m * 0.22, WHITE, sw)
        return finish(img, w, h)

    if "delete_recycler" in name:
        draw_rounded_badge(draw, W, H, m * 0.10, m * 0.22, TEAL)
        draw.rectangle([W * 0.30, H * 0.34, W * 0.70, H * 0.76], outline=WHITE, width=sw)
        draw.line([(W * 0.24, H * 0.32), (W * 0.76, H * 0.32)], fill=WHITE, width=sw)
        return finish(img, w, h)

    if "delete_versioning" in name or "time.png" in name or "cmp_time.png" in name:
        draw.ellipse([m * 0.10, m * 0.10, W - m * 0.10, H - m * 0.10], fill=INDIGO)
        draw.line([(cx, cy), (cx, H * 0.28)], fill=WHITE, width=sw)
        draw.line([(cx, cy), (W * 0.68, cy)], fill=WHITE, width=sw)
        return finish(img, w, h)

    if "swap" in name:
        draw_arrow(draw, W * 0.16, H * 0.34, W * 0.84, H * 0.34, COBALT, sw, m * 0.20)
        draw_arrow(draw, W * 0.84, H * 0.66, W * 0.16, H * 0.66, TEAL, sw, m * 0.20)
        return finish(img, w, h)

    if "filter" in name or "options_filter" in name:
        col = TEAL if "include" in name else (CRIMSON if "exclude" in name else SLATE)
        pts = [(W * 0.14, H * 0.20), (W * 0.86, H * 0.20), (W * 0.58, H * 0.54), (W * 0.58, H * 0.82), (W * 0.42, H * 0.76), (W * 0.42, H * 0.54)]
        draw.polygon(pts, fill=col)
        return finish(img, w, h)

    if name in ("viewtype_cmp_result.png", "viewtype_sync_action.png"):
        col = COBALT if "cmp" in name else TEAL
        draw_rounded_badge(draw, W, H, m * 0.10, m * 0.25, col)
        draw.rectangle([W * 0.16, H * 0.28, W * 0.44, H * 0.72], fill=WHITE)
        draw.rectangle([W * 0.56, H * 0.28, W * 0.84, H * 0.72], fill=(200, 230, 255, 255))
        return finish(img, w, h)

    # Clean geometric fallback for remaining utility icons (settings, save, new, batch, etc.)
    accent_col = COBALT
    if "save" in name or "add" in name or "new" in name:
        accent_col = TEAL
    elif "retry" in name or "update" in name or "speed" in name or "progress" in name:
        accent_col = AMBER
    elif "heart" in name:
        accent_col = CRIMSON
    elif "settings" in name or "command" in name or "database" in name or "log" in name:
        accent_col = SLATE

    draw_rounded_badge(draw, W, H, m * 0.12, m * 0.22, accent_col)
    if "add" in name or "new" in name:
        draw_plus(draw, cx, cy, m * 0.24, WHITE, sw)
    elif "save" in name:
        draw.rectangle([W * 0.28, H * 0.26, W * 0.72, H * 0.74], outline=WHITE, width=sw)
        draw.rectangle([W * 0.38, H * 0.26, W * 0.62, H * 0.42], fill=WHITE)
    elif "up" in name:
        draw_arrow(draw, cx, H * 0.76, cx, H * 0.24, WHITE, sw, m * 0.24)
    elif "down" in name:
        draw_arrow(draw, cx, H * 0.24, cx, H * 0.76, WHITE, sw, m * 0.24)
    else:
        draw.ellipse([W * 0.32, H * 0.32, W * 0.68, H * 0.68], outline=WHITE, width=sw)

    return finish(img, w, h)


def main() -> int:
    repo_root = Path(__file__).resolve().parents[2]
    icons_zip = repo_root / "FreeFileSync" / "Build" / "Resources" / "Icons.zip"
    if not icons_zip.exists():
        print(f"ERROR: {icons_zip} not found", file=sys.stderr)
        return 1

    app_icons_dir = Path(__file__).resolve().parent / "app_icons"
    PRESERVE_PREFIXES = ("flag_", "macos_full_access_")
    PRESERVE_EXACT = {"notch.png"}

    entries: list[tuple[str, bytes]] = []
    with zipfile.ZipFile(icons_zip, "r") as zin:
        for info in zin.infolist():
            name = info.filename
            raw = zin.read(name)
            if name in PRESERVE_EXACT or name.startswith(PRESERVE_PREFIXES):
                entries.append((name, raw))
                continue
            with Image.open(io.BytesIO(raw)) as im:
                w, h = im.size
            custom_asset = app_icons_dir / name
            if custom_asset.is_file():
                with Image.open(custom_asset) as cim:
                    cim = cim.convert("RGBA")
                    if cim.size != (w, h):
                        cim = cim.resize((w, h), Image.Resampling.LANCZOS)
                    buf = io.BytesIO()
                    cim.save(buf, format="PNG", optimize=True)
                    rendered = buf.getvalue()
            else:
                rendered = render_icon(name, w, h)
            entries.append((name, rendered))

    tmp_zip = icons_zip.with_suffix(".zip.tmp")
    with zipfile.ZipFile(tmp_zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as zout:
        for name, data in entries:
            zi = zipfile.ZipInfo(name, date_time=(2026, 12, 16, 0, 0, 0))
            zi.compress_type = zipfile.ZIP_DEFLATED
            zout.writestr(zi, data)

    # Verify CRC32 of every entry
    with zipfile.ZipFile(tmp_zip, "r") as zchk:
        bad = zchk.testzip()
        if bad is not None:
            print(f"ERROR: CRC check failed on {bad}", file=sys.stderr)
            return 1
        for info in zchk.infolist():
            data = zchk.read(info.filename)
            if (zlib.crc32(data) & 0xFFFFFFFF) != info.CRC:
                print(f"ERROR: CRC mismatch for {info.filename}", file=sys.stderr)
                return 1

    tmp_zip.replace(icons_zip)
    animal_src = Path(__file__).resolve().parent / "Animal.dat"
    animal_dst = icons_zip.parent / "Animal.dat"
    if animal_src.exists() and not animal_dst.exists():
        animal_dst.write_bytes(animal_src.read_bytes())
    print(f"Generated {len(entries)} Fluent HiDPI icons in {icons_zip} (all CRC32 verified).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

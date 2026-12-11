#!/usr/bin/env python3
"""Patch Spotify Flatpak's chrome_100_percent.pak and chrome_200_percent.pak
to replace CEF's legacy blue DefaultFrameView assets with a pure-black frame
and GNOME Libadwaita-sized circular window controls."""

import io
import pathlib
import struct
import sys
from PIL import Image, ImageDraw

CANDIDATE_DIRS = [
    pathlib.Path(
        "/var/lib/flatpak/app/com.spotify.Client/current/active/files/extra/share/spotify"
    ),
    pathlib.Path.home()
    / ".local/share/flatpak/app/com.spotify.Client/current/active/files/extra/share/spotify",
]
OUT_DIR = pathlib.Path.home() / ".var/app/com.spotify.Client/config/gnome-theme"

# Pure black window frame matching Spotify's top bar, with Adwaita Dark buttons
BG_ACTIVE = (0, 0, 0, 255)         # #000000 (Spotify black)
BG_INACTIVE = (0, 0, 0, 255)       # #000000 (Spotify black)

BTN_NORMAL = (52, 52, 58, 255)     # #34343a (Adwaita circular button normal)
BTN_HOVER = (70, 70, 78, 255)      # #46464e (Adwaita circular button hover)
BTN_PRESSED = (90, 90, 100, 255)   # #5a5a64 (Adwaita circular button pressed)
BTN_INACTIVE = (42, 42, 48, 255)   # #2a2a30

ICON_NORMAL = (232, 232, 236, 255)
ICON_HOVER = (255, 255, 255, 255)
ICON_INACTIVE = (150, 150, 158, 255)


def find_spotify_dir() -> pathlib.Path:
    for d in CANDIDATE_DIRS:
        if (d / "chrome_100_percent.pak").is_file():
            return d
    sys.exit(
        "Error: Could not find Spotify Flatpak (com.spotify.Client) pak files.\n"
        "Make sure com.spotify.Client is installed via Flatpak."
    )


def img_to_png(im: Image.Image) -> bytes:
    buf = io.BytesIO()
    im.save(buf, format="PNG", optimize=True)
    return buf.getvalue()


def make_solid(w: int, h: int, color: tuple) -> bytes:
    return img_to_png(Image.new("RGBA", (w, h), color))


def make_button(w: int, h: int, kind: str, state: str, dpi_scale: int = 1) -> bytes:
    """Render a crisp 4x-supersampled GNOME Libadwaita circular window button."""
    ss = 4
    W, H = w * ss, h * ss
    im = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    draw = ImageDraw.Draw(im)

    if state == "normal":
        bg, fg = BTN_NORMAL, ICON_NORMAL
    elif state == "hover":
        bg, fg = BTN_HOVER, ICON_HOVER
    elif state == "pressed":
        bg, fg = BTN_PRESSED, ICON_HOVER
    else:
        bg, fg = BTN_INACTIVE, ICON_INACTIVE

    # Exact 24 DIP GNOME Files / Libadwaita circular pill centered in 30x32 DIP box
    diam = 24 * dpi_scale * ss
    cx = W // 2
    cy = H // 2
    r = diam // 2
    draw.ellipse((cx - r, cy - r, cx + r, cy + r), fill=bg)

    # GNOME symbolic window-control icon geometry (~8.5 DIP span, ~1.5 DIP stroke)
    ir = int(round(4.2 * dpi_scale * ss))
    lw = max(int(round(1.5 * dpi_scale * ss)), 2)

    if kind == "close":
        draw.line((cx - ir, cy - ir, cx + ir, cy + ir), fill=fg, width=lw)
        draw.line((cx - ir, cy + ir, cx + ir, cy - ir), fill=fg, width=lw)
    elif kind == "maximize":
        draw.rectangle((cx - ir, cy - ir, cx + ir, cy + ir), outline=fg, width=lw)
    elif kind == "minimize":
        y = cy + int(round(2.5 * dpi_scale * ss))
        draw.line((cx - ir, y, cx + ir, y), fill=fg, width=lw)
    elif kind == "restore":
        off = int(round(1.6 * dpi_scale * ss))
        # Back square (top-right)
        draw.rectangle(
            (cx - ir + off, cy - ir, cx + ir, cy + ir - off), outline=fg, width=lw
        )
        # Front square (bottom-left) filled with bg first to mask overlap
        draw.rectangle(
            (cx - ir, cy - ir + off, cx + ir - off, cy + ir),
            fill=bg,
            outline=fg,
            width=lw,
        )

    out = im.resize((w, h), Image.Resampling.LANCZOS)
    return img_to_png(out)


def make_border_asset(orig_im: Image.Image) -> bytes:
    """Fill window and client-edge border assets with opaque black so the
    underlying grey fallback frame color cannot bleed through transparent pixels."""
    w, h = orig_im.size
    return make_solid(w, h, BG_ACTIVE)


BUTTON_MAP = {
    # Legacy DefaultFrameView buttons (50713-50730)
    50713: ("close", "normal"),
    50714: ("close", "hover"),
    50715: ("close", "pressed"),
    50723: ("maximize", "normal"),
    50724: ("maximize", "hover"),
    50725: ("maximize", "pressed"),
    50726: ("minimize", "normal"),
    50727: ("minimize", "hover"),
    50728: ("minimize", "pressed"),
    50729: ("restore", "normal"),
    50730: ("restore", "hover"),
    # Alternate Chromium caption buttons (16241-16257)
    16241: ("close", "normal"),
    16242: ("close", "hover"),
    16243: ("close", "pressed"),
    16244: ("close", "inactive"),
    16245: ("restore", "inactive"),
    16246: ("restore", "hover"),
    16247: ("restore", "normal"),
    16248: ("restore", "pressed"),
    16249: ("maximize", "inactive"),
    16250: ("maximize", "inactive"),
    16251: ("maximize", "hover"),
    16252: ("maximize", "normal"),
    16253: ("maximize", "pressed"),
    16254: ("minimize", "inactive"),
    16255: ("minimize", "hover"),
    16256: ("minimize", "normal"),
    16257: ("minimize", "pressed"),
}


def patch_pak(src_path: pathlib.Path, dst_path: pathlib.Path, dpi_scale: int = 1) -> int:
    data = src_path.read_bytes()
    ver, enc, rcount, acount = struct.unpack_from("<IB3xHH", data, 0)
    assert ver == 5, f"Unexpected pak version: {ver}"

    # Read resource table (rcount + 1 entries; last is sentinel)
    entries = []
    pos = 12
    for i in range(rcount + 1):
        rid, off = struct.unpack_from("<HI", data, pos + i * 6)
        entries.append((rid, off))

    # Read alias table immediately following the sentinel entry
    alias_pos = pos + (rcount + 1) * 6
    aliases = []
    for i in range(acount):
        aid, target_idx = struct.unpack_from("<HH", data, alias_pos + i * 4)
        aliases.append((aid, target_idx))

    # Extract & patch resource blobs
    blobs = []
    patched_count = 0
    for i in range(rcount):
        rid, off = entries[i]
        _, next_off = entries[i + 1]
        chunk = data[off:next_off]

        if chunk.startswith(b"\x89PNG"):
            orig_im = Image.open(io.BytesIO(chunk)).convert("RGBA")
            w, h = orig_im.size
            if rid == 50721:
                chunk = make_solid(w, h, BG_ACTIVE)
                patched_count += 1
            elif rid == 50722:
                chunk = make_solid(w, h, BG_INACTIVE)
                patched_count += 1
            elif rid in BUTTON_MAP:
                kind, state = BUTTON_MAP[rid]
                bw, bh = 30 * dpi_scale, 32 * dpi_scale
                chunk = make_button(bw, bh, kind, state, dpi_scale=dpi_scale)
                patched_count += 1
            elif (50710 <= rid <= 50720) or (50732 <= rid <= 50757):
                chunk = make_border_asset(orig_im)
                patched_count += 1

        blobs.append((rid, chunk))

    # Rebuild DataPack v5
    out = bytearray()
    out += struct.pack("<IB3xHH", ver, enc, rcount, acount)

    data_offset = 12 + (rcount + 1) * 6 + acount * 4
    cur = data_offset
    for rid, chunk in blobs:
        out += struct.pack("<HI", rid, cur)
        cur += len(chunk)
    # Sentinel entry
    out += struct.pack("<HI", 0, cur)

    for aid, target_idx in aliases:
        out += struct.pack("<HH", aid, target_idx)

    for _, chunk in blobs:
        out += chunk

    dst_path.parent.mkdir(parents=True, exist_ok=True)
    dst_path.write_bytes(out)
    return patched_count


def main() -> None:
    src_dir = find_spotify_dir()
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    size_lines = []
    for name, dpi_scale in (
        ("chrome_100_percent.pak", 1),
        ("chrome_200_percent.pak", 2),
    ):
        src = src_dir / name
        dst = OUT_DIR / name
        n = patch_pak(src, dst, dpi_scale=dpi_scale)
        size_lines.append(f"{name}={src.stat().st_size}")
        print(f"Patched {name}: {n} assets -> {dst} ({dst.stat().st_size} bytes)")
    (OUT_DIR / "source_sizes.txt").write_text("\n".join(size_lines) + "\n")


if __name__ == "__main__":
    main()

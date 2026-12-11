# spotify-gnome-wayland

Fix Spotify's legacy blue CEF window decorations on **GNOME Wayland** — **without falling back to X11/XWayland**.

![Spotify on GNOME Wayland with black titlebar and Adwaita window controls](screenshot.png)

## Why?

Newer versions of the official Spotify Flatpak (`com.spotify.Client`) run natively on Wayland via CEF (Chromium Embedded Framework). Because GNOME/Mutter does not implement Server-Side Decorations (`xdg-decoration-unstable-v1`), CEF falls back to Chromium's legacy `DefaultFrameView` (upstream [CEF Issue #4061](https://github.com/chromiumembedded/cef/issues/4061)) — rendering an outdated blue titlebar, grey borders, and tiny Windows/Chrome-era caption buttons.

Most workarounds force Spotify back to X11/XWayland, which causes blurry fractional scaling and defeats native Wayland.

## What this does

Without touching any root/system Flatpak files, this project installs a lightweight user-space theme patch inside `~/.var/app/com.spotify.Client/config/gnome-theme/`:

1. **`patch_paks.py`** generates patched copies of Spotify's `chrome_100_percent.pak` and `chrome_200_percent.pak` (1× and 2× HiDPI):
   * Pure black (`#000000`) titlebar and opaque black window borders on all four sides (matching Spotify's top bar seamlessly).
   * Crisp 4×-supersampled **GNOME Libadwaita-style circular window buttons** (`24 DIP` diameter, `6 DIP` spacing — matching GNOME Files/Nautilus).
2. **`spotify-gnome-pak.so`** (loaded via `flatpak override --user --env=LD_PRELOAD=...`):
   * Transparently redirects Spotify's `.pak` file opens to the patched copies (with automatic size-based freshness checking so Flatpak updates never load stale `.pak` files).
   * Dynamically locates `DefaultFrameView::NonClientTopBorderHeight()` in `libcef.so` via an exact 15-byte signature check and adjusts the titlebar height (~36–41 DIPs) so the full 24px GNOME buttons fit cleanly with balanced padding.

## Requirements

* Spotify installed via Flatpak (`com.spotify.Client`, system or user install)
* `gcc`
* `python3` with Pillow (`python-pillow` / `python3-pil` / `pip install pillow`)

## Installation

```bash
git clone https://github.com/SpikePy/spotify-gnome-wayland.git
cd spotify-gnome-wayland
./install.sh
```

Then restart Spotify.

## After a Spotify Flatpak Update

If a Spotify update ships new `.pak` files, the shim safely falls back to the stock `.pak` files so nothing breaks. To re-apply the black frame and GNOME buttons:

```bash
python3 ~/.var/app/com.spotify.Client/config/gnome-theme/patch_paks.py
```

(The titlebar height patch scans `libcef.so` dynamically and survives minor updates automatically.)

## Uninstall

```bash
./uninstall.sh
```

Or manually:

```bash
flatpak override --user --unset-env=LD_PRELOAD com.spotify.Client
rm -rf ~/.var/app/com.spotify.Client/config/gnome-theme
```

## License

MIT

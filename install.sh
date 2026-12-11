#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET_DIR="$HOME/.var/app/com.spotify.Client/config/gnome-theme"

# Check dependencies
for cmd in flatpak gcc python3; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "Error: '$cmd' is required but not installed." >&2
        exit 1
    fi
done

if ! python3 -c "import PIL" >/dev/null 2>&1; then
    echo "Error: Python Pillow (PIL) is required (e.g. 'python-pillow' or 'pip install pillow')." >&2
    exit 1
fi

if ! flatpak info com.spotify.Client >/dev/null 2>&1; then
    echo "Error: Flatpak 'com.spotify.Client' is not installed." >&2
    exit 1
fi

mkdir -p "$TARGET_DIR"
cp "$SCRIPT_DIR/patch_paks.py" "$TARGET_DIR/patch_paks.py"
cp "$SCRIPT_DIR/spotify-gnome-pak.c" "$TARGET_DIR/spotify-gnome-pak.c"
chmod +x "$TARGET_DIR/patch_paks.py"

echo "Compiling LD_PRELOAD shim..."
gcc -shared -fPIC -O2 -Wall -Wextra \
    -o "$TARGET_DIR/spotify-gnome-pak.so" \
    "$TARGET_DIR/spotify-gnome-pak.c" -ldl

echo "Generating patched .pak files..."
python3 "$TARGET_DIR/patch_paks.py"

echo "Applying Flatpak user override..."
flatpak override --user \
    --env="LD_PRELOAD=$TARGET_DIR/spotify-gnome-pak.so" \
    com.spotify.Client

echo ""
echo "Done! Restart Spotify to apply the GNOME dark Wayland titlebar."

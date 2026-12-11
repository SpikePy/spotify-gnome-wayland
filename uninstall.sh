#!/usr/bin/env bash
set -euo pipefail

TARGET_DIR="$HOME/.var/app/com.spotify.Client/config/gnome-theme"

echo "Removing Flatpak LD_PRELOAD override for com.spotify.Client..."
flatpak override --user --unset-env=LD_PRELOAD com.spotify.Client 2>/dev/null || true

if [ -d "$TARGET_DIR" ]; then
    echo "Removing $TARGET_DIR..."
    rm -rf "$TARGET_DIR"
fi

echo "Done! Restart Spotify to restore default behavior."

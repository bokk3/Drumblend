#!/usr/bin/env bash
# DrumBlend macOS uninstaller (SPEC INS-02).
# Removes installed binaries only; never touches user libraries, imported audio, presets, settings, or recordings.

set -euo pipefail

PRODUCT_NAME="${1:-${PRODUCT_NAME:-DrumBlend}}"

echo "Removing ${PRODUCT_NAME} binaries (user libraries, presets, settings, and recordings are NOT touched)..."
sudo rm -rf "/Library/Audio/Plug-Ins/Components/${PRODUCT_NAME}.component"
sudo rm -rf "/Library/Audio/Plug-Ins/VST3/${PRODUCT_NAME}.vst3"
sudo rm -rf "/Applications/${PRODUCT_NAME}.app"
sudo rm -f "/usr/local/bin/drumblend-import"

echo "Refreshing Audio Unit cache..."
killall -9 AudioComponentRegistrar 2>/dev/null || true

echo "Done."

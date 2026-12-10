#!/usr/bin/env bash
# Builds (first time) and starts the Bedaya MQTT monitor.
# Clears the GTK/GIO paths the VS Code snap leaks into its terminal; with
# them the app crashes at start ("Settings schema ... antialiasing").
set -euo pipefail
cd "$(dirname "$0")"
app=build/linux/x64/release/bundle/bedaya_monitor
[[ -x $app ]] || flutter build linux --release
exec env -u GSETTINGS_SCHEMA_DIR -u GTK_PATH -u GTK_EXE_PREFIX \
  -u GTK_IM_MODULE_FILE -u GIO_MODULE_DIR \
  XDG_DATA_DIRS="${XDG_DATA_DIRS_VSCODE_SNAP_ORIG:-/usr/local/share:/usr/share}" \
  "$app" "$@"

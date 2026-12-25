#!/bin/bash
# Double-click to remove PocketMonitor from Premiere Pro.
plugin="/Library/Application Support/Adobe/Common/Plug-ins/7.0/MediaCore/PocketMonitor.bundle"
if [ ! -e "$plugin" ]; then
  echo "PocketMonitor is not installed."
  exit 0
fi
echo "Removing PocketMonitor. Enter your Mac password if asked (nothing is shown while you type)."
if sudo rm -rf "$plugin"; then
  sudo pkgutil --forget io.github.mo7dm.pocketmonitor >/dev/null 2>&1
  echo "Removed. If Premiere Pro is open, restart it."
  echo "Your settings are still in ~/Library/Application Support/PocketMonitor"
else
  echo "Nothing was removed."
  exit 1
fi

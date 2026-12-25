#!/bin/bash
# Builds the Mac installer. Normally run by: cmake --build build --target dist
# Usage: package.sh <PocketMonitor.bundle> <version> <output folder>
set -euo pipefail
bundle=$1 version=$2 out=$3
here=$(cd "$(dirname "$0")" && pwd)

rm -rf "$out"
mkdir -p "$out/work/root" "$out/PocketMonitor"
ditto "$bundle" "$out/work/root/PocketMonitor.bundle"
# Ad-hoc signature: Apple silicon refuses unsigned code, and this is enough for Premiere.
codesign --force --sign - "$out/work/root/PocketMonitor.bundle"
codesign --verify --strict "$out/work/root/PocketMonitor.bundle"

# Without this, Installer may "update" a copy it finds elsewhere on the disk
# (such as the build folder) instead of installing into Adobe's folder.
pkgbuild --analyze --root "$out/work/root" "$out/work/component.plist" >/dev/null
plutil -replace 0.BundleIsRelocatable -bool NO "$out/work/component.plist"

pkgbuild --root "$out/work/root" --component-plist "$out/work/component.plist" \
  --identifier io.github.mo7dm.pocketmonitor --version "$version" \
  --install-location "/Library/Application Support/Adobe/Common/Plug-ins/7.0/MediaCore" \
  "$out/work/PocketMonitor-component.pkg"
sed "s/@VERSION@/$version/" "$here/distribution.xml" > "$out/work/distribution.xml"
productbuild --distribution "$out/work/distribution.xml" --package-path "$out/work" \
  --resources "$here/resources" "$out/PocketMonitor/Install PocketMonitor.pkg"

cp "$here/Uninstall.command" "$here/HOW-TO-INSTALL.txt" "$here/../../LICENSE" "$out/PocketMonitor/"
ditto -c -k --norsrc --noextattr --keepParent "$out/PocketMonitor" "$out/PocketMonitor-$version-mac.zip"
rm -rf "$out/work"
echo "Package: $out/PocketMonitor-$version-mac.zip"

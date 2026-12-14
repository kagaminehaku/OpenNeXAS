#!/usr/bin/env bash
# Packages a published macOS folder into an ad-hoc signed OpenNeXAS.app (from OpenShiina's
# tools/package-macos.sh):
#   tools/package-macos.sh <publish-dir> <out-app> <version> <icon.png>
set -euo pipefail

publish_dir="$1"
app_dir="$2"
version="$3"
icon_png="$4"

# CFBundleVersion takes dotted numbers only
short_version="${version%%-*}"
[ -n "$short_version" ] || short_version="0.0.0"

rm -rf "$app_dir"
mkdir -p "$app_dir/Contents/MacOS" "$app_dir/Contents/Resources"
cp -R "$publish_dir"/. "$app_dir/Contents/MacOS/"
rm -f "$app_dir/Contents/MacOS/"*.pdb
chmod +x "$app_dir/Contents/MacOS/OpenNeXAS"

# The icon: an .iconset made from the PNG, then iconutil
if [ -f "$icon_png" ] && command -v iconutil >/dev/null 2>&1; then
  iconset="$(mktemp -d)/icon.iconset"
  mkdir -p "$iconset"
  for size in 16 32 128 256 512; do
    sips -z $size $size "$icon_png" --out "$iconset/icon_${size}x${size}.png" >/dev/null
    double=$((size * 2))
    sips -z $double $double "$icon_png" --out "$iconset/icon_${size}x${size}@2x.png" >/dev/null
  done
  iconutil -c icns "$iconset" -o "$app_dir/Contents/Resources/icon.icns"
fi

cat > "$app_dir/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleDevelopmentRegion</key>
  <string>en</string>
  <key>CFBundleDisplayName</key>
  <string>OpenNeXAS</string>
  <key>CFBundleExecutable</key>
  <string>OpenNeXAS</string>
  <key>CFBundleIconFile</key>
  <string>icon.icns</string>
  <key>CFBundleIdentifier</key>
  <string>com.kagaminehaku.opennexas</string>
  <key>CFBundleInfoDictionaryVersion</key>
  <string>6.0</string>
  <key>CFBundleName</key>
  <string>OpenNeXAS</string>
  <key>CFBundlePackageType</key>
  <string>APPL</string>
  <key>CFBundleShortVersionString</key>
  <string>${version}</string>
  <key>CFBundleVersion</key>
  <string>${short_version}</string>
  <key>LSMinimumSystemVersion</key>
  <string>13.3</string>
  <key>NSHighResolutionCapable</key>
  <true/>
</dict>
</plist>
EOF

# Ad-hoc signatures for every dylib, then the bundle (Apple Silicon will not run unsigned code).
# The dylibs' own signatures go first: codesign will not replace some of .NET's.
if command -v codesign >/dev/null 2>&1; then
  find "$app_dir/Contents/MacOS" -type f -name '*.dylib' -exec codesign --remove-signature {} \;
  find "$app_dir/Contents/MacOS" -type f -name '*.dylib' -exec codesign --force --timestamp=none --sign - {} +
  codesign --force --deep --timestamp=none --sign - "$app_dir"
fi

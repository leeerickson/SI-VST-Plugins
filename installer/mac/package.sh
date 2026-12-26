#!/usr/bin/env bash
# macOS: signs the plugin bundles in dist-mac/{VST3,AU,CLAP,VST2}, notarizes and staples them, then makes
#   out-mac/StreamingIdiot-Plugins-<version>-macOS.pkg   (installer: puts each format in /Library/Audio/Plug-Ins)
#   out-mac/StreamingIdiot-Plugins-<version>-macOS.zip   (the bundles, to copy by hand)
#   installer/mac/package.sh <version>
#
# MAC_SIGN_IDENTITY      "Developer ID Application: ..." in the keychain: signs the bundles (hardened runtime)
# MAC_INSTALLER_IDENTITY "Developer ID Installer: ..." in the keychain (optional): signs the .pkg
# APPLE_ID / APPLE_APP_PASSWORD / APPLE_TEAM_ID: notarize (bundles, then the .pkg) and staple
# Without a certificate the bundles are ad-hoc signed (fine on Apple Silicon; macOS may still ask once).
set -euo pipefail
cd "$(dirname "$0")/../.."
VERSION=$1
SRC=dist-mac
OUT=out-mac
mkdir -p "$OUT"
NOTARIZE=0
if [ -n "${MAC_SIGN_IDENTITY:-}" ] && [ -n "${APPLE_ID:-}" ] && [ -n "${APPLE_APP_PASSWORD:-}" ] && [ -n "${APPLE_TEAM_ID:-}" ]; then
  NOTARIZE=1
fi

notarize() {
  local out; out=$(mktemp)
  xcrun notarytool submit "$1" --apple-id "$APPLE_ID" --password "$APPLE_APP_PASSWORD" --team-id "$APPLE_TEAM_ID" \
    --wait --timeout 30m --output-format json | tee "$out"
  if ! grep -q '"status" *: *"Accepted"' "$out"; then
    id=$(grep -o '"id" *: *"[^"]*"' "$out" | head -1 | cut -d'"' -f4)
    [ -n "$id" ] && xcrun notarytool log "$id" --apple-id "$APPLE_ID" --password "$APPLE_APP_PASSWORD" --team-id "$APPLE_TEAM_ID" || true
    echo "NOTARIZATION FAILED for $1"; exit 1
  fi
  rm -f "$out"
}

bundles=()
while IFS= read -r -d '' b; do bundles+=("$b"); done < <(find "$SRC" -mindepth 2 -maxdepth 2 -type d \
  \( -name "*.vst3" -o -name "*.component" -o -name "*.clap" -o -name "*.vst" \) -print0)
echo "${#bundles[@]} plugin bundles"
xattr -cr "$SRC"
for b in "${bundles[@]}"; do
  if [ -n "${MAC_SIGN_IDENTITY:-}" ]; then
    codesign --force --timestamp --options runtime -s "$MAC_SIGN_IDENTITY" "$b"
  else
    codesign --force -s - "$b"
  fi
  codesign --verify --strict "$b"
done
echo "bundles signed with: ${MAC_SIGN_IDENTITY:-ad-hoc}"

if [ $NOTARIZE = 1 ]; then
  (cd "$SRC" && ditto -c -k . "../$OUT/notarize.zip")
  notarize "$OUT/notarize.zip"
  rm -f "$OUT/notarize.zip"
  for b in "${bundles[@]}"; do xcrun stapler staple -q "$b"; done
  echo "bundles notarized and stapled"
fi

# the hand-copy zip
rm -f "$OUT/StreamingIdiot-Plugins-$VERSION-macOS.zip"
(cd "$SRC" && ditto -c -k --sequesterRsrc . "../$OUT/StreamingIdiot-Plugins-$VERSION-macOS.zip")

# the installer: one component package per format, so the user can untick formats
WORK=$(mktemp -d)
CHOICES=()
for fmt in VST3:VST3 AU:Components CLAP:CLAP VST2:VST; do
  name=${fmt%%:*}; dest=${fmt#*:}; lname=$(echo "$name" | tr '[:upper:]' '[:lower:]')
  [ -d "$SRC/$name" ] || continue
  root="$WORK/root-$name"; mkdir -p "$root"
  ditto "$SRC/$name" "$root"
  pkgbuild --analyze --root "$root" "$WORK/$name.plist" >/dev/null
  # install exactly where we say, even if an older copy was moved somewhere else
  python3 - "$WORK/$name.plist" <<'PY'
import plistlib, sys
p = sys.argv[1]
with open(p, "rb") as fh:
    items = plistlib.load(fh)
def fix(entries):
    for e in entries:
        if "RootRelativeBundlePath" in e:
            e["BundleIsRelocatable"] = False
        fix(e.get("ChildBundles", []))
fix(items)
with open(p, "wb") as fh:
    plistlib.dump(items, fh)
PY
  pkgbuild --root "$root" --component-plist "$WORK/$name.plist" --install-location "/Library/Audio/Plug-Ins/$dest" \
    --identifier "com.streamingidiot.plugins.$lname" --version "$VERSION" "$WORK/$name.pkg" >/dev/null
  CHOICES+=("$name")
done
{
  echo '<?xml version="1.0" encoding="utf-8"?>'
  echo '<installer-gui-script minSpecVersion="2">'
  echo "  <title>StreamingIdiot Plugins $VERSION</title>"
  echo '  <options customize="allow" require-scripts="false" hostArchitectures="arm64,x86_64"/>'
  echo '  <domains enable_localSystem="true"/>'
  echo '  <choices-outline>'
  for c in "${CHOICES[@]}"; do echo "    <line choice=\"$c\"/>"; done
  echo '  </choices-outline>'
  for c in "${CHOICES[@]}"; do
    lc=$(echo "$c" | tr '[:upper:]' '[:lower:]')
    case $c in AU) t="Audio Unit (Logic, GarageBand)";; VST2) t="VST2";; *) t=$c;; esac
    echo "  <choice id=\"$c\" title=\"$t\"><pkg-ref id=\"com.streamingidiot.plugins.$lc\"/></choice>"
    echo "  <pkg-ref id=\"com.streamingidiot.plugins.$lc\" version=\"$VERSION\">$c.pkg</pkg-ref>"
  done
  echo '</installer-gui-script>'
} > "$WORK/distribution.xml"
PKG="$OUT/StreamingIdiot-Plugins-$VERSION-macOS.pkg"
if [ -n "${MAC_INSTALLER_IDENTITY:-}" ]; then
  productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" --sign "$MAC_INSTALLER_IDENTITY" --timestamp "$PKG"
else
  productbuild --distribution "$WORK/distribution.xml" --package-path "$WORK" "$PKG"
fi
rm -rf "$WORK"
if [ -n "${MAC_INSTALLER_IDENTITY:-}" ]; then
  pkgutil --check-signature "$PKG"
  if [ $NOTARIZE = 1 ]; then
    notarize "$PKG"
    xcrun stapler staple "$PKG" && xcrun stapler validate "$PKG"
  fi
else
  echo "installer not signed (no 'Developer ID Installer' certificate): macOS asks before opening it (right-click > Open)"
fi
ls -la "$OUT"

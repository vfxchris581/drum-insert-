#!/usr/bin/env bash
# Drum Insert - macOS installer package + DMG.
#
#   packaging/macos/make_dmg.sh <path/to/Drum Insert.vst3> <version> <output dir>
#
# Produces <output dir>/DrumInsert-<version>-macOS.dmg containing:
#   - "Install Drum Insert.pkg"  (installs to /Library/Audio/Plug-Ins/VST3)
#   - "Read Me.txt", LICENSE, third-party notices
#
# Signing and notarization run only when these environment variables are set:
#   MACOS_SIGN_APP_IDENTITY        e.g. "Developer ID Application: Your Name (TEAMID)"
#   MACOS_SIGN_INSTALLER_IDENTITY  e.g. "Developer ID Installer: Your Name (TEAMID)"
#   APPLE_ID, APPLE_APP_PASSWORD, APPLE_TEAM_ID      (notarytool credentials)
# Without them the plugin keeps its ad-hoc signature and the package is unsigned.
set -euo pipefail

BUNDLE="$1"
VERSION="$2"
OUT="$(mkdir -p "$3" && cd "$3" && pwd)"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"

test -d "$BUNDLE" || { echo "Bundle not found: $BUNDLE"; exit 1; }

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

# 1. Stage the bundle exactly as it will be installed.
mkdir -p "$WORK/root/Library/Audio/Plug-Ins/VST3"
ditto "$BUNDLE" "$WORK/root/Library/Audio/Plug-Ins/VST3/Drum Insert.vst3"
STAGED="$WORK/root/Library/Audio/Plug-Ins/VST3/Drum Insert.vst3"
SCANNER="$STAGED/Contents/Resources/DrumInsertScanner.app"

# 2. Code signing (inside-out: scanner helper first, then the plugin).
if [ -n "${MACOS_SIGN_APP_IDENTITY:-}" ]; then
    echo "Signing with: $MACOS_SIGN_APP_IDENTITY"
    codesign --force --timestamp --options runtime \
        --entitlements "$HERE/scanner.entitlements" \
        --sign "$MACOS_SIGN_APP_IDENTITY" "$SCANNER"
    codesign --force --timestamp --options runtime \
        --sign "$MACOS_SIGN_APP_IDENTITY" "$STAGED"
else
    echo "No signing identity: keeping ad-hoc signatures (local use / testing only)."
    codesign --force --sign - --entitlements "$HERE/scanner.entitlements" "$SCANNER"
    codesign --force --sign - "$STAGED"
fi
codesign --verify --deep --strict --verbose=2 "$STAGED"

# 3. Component package + product archive with licence and welcome pages.
# Never let Installer "relocate" the plugin to wherever an older copy happens to be.
pkgbuild --analyze --root "$WORK/root" "$WORK/components.plist"
for i in $(seq 0 20); do
    /usr/libexec/PlistBuddy -c "Set :$i:BundleIsRelocatable false" "$WORK/components.plist" 2>/dev/null || break
done
pkgbuild --root "$WORK/root" \
         --component-plist "$WORK/components.plist" \
         --identifier com.vfxchris581.druminsert.vst3 \
         --version "$VERSION" \
         --install-location / \
         --scripts "$HERE/scripts" \
         "$WORK/DrumInsertVST3.pkg"

mkdir -p "$WORK/resources"
cp "$ROOT/LICENSE.md" "$WORK/resources/LICENSE.txt"
sed "s/@VERSION@/$VERSION/g" "$HERE/welcome.txt" > "$WORK/resources/welcome.txt"
sed "s/@VERSION@/$VERSION/g" "$HERE/distribution.xml" > "$WORK/distribution.xml"

PKG="$WORK/dmg/Install Drum Insert.pkg"
mkdir -p "$WORK/dmg"
SIGN_PKG=()
if [ -n "${MACOS_SIGN_INSTALLER_IDENTITY:-}" ]; then
    SIGN_PKG=(--sign "$MACOS_SIGN_INSTALLER_IDENTITY" --timestamp)
fi
productbuild --distribution "$WORK/distribution.xml" \
             --resources "$WORK/resources" \
             --package-path "$WORK" \
             ${SIGN_PKG[@]+"${SIGN_PKG[@]}"} \
             "$PKG"

# 4. Notarize and staple the installer package.
if [ -n "${MACOS_SIGN_INSTALLER_IDENTITY:-}" ] && [ -n "${APPLE_ID:-}" ]; then
    xcrun notarytool submit "$PKG" --apple-id "$APPLE_ID" --password "$APPLE_APP_PASSWORD" \
        --team-id "$APPLE_TEAM_ID" --wait
    xcrun stapler staple "$PKG"
fi

# 5. Disk image.
sed "s/@VERSION@/$VERSION/g" "$HERE/readme.txt" > "$WORK/dmg/Read Me.txt"
cp "$ROOT/LICENSE.md" "$WORK/dmg/LICENSE.txt"
cp "$ROOT/THIRD_PARTY_NOTICES.md" "$WORK/dmg/Third-party notices.txt"

DMG="$OUT/DrumInsert-$VERSION-macOS.dmg"
rm -f "$DMG"
hdiutil create -volname "Drum Insert $VERSION" -srcfolder "$WORK/dmg" -fs HFS+ -format UDZO -ov "$DMG"

if [ -n "${MACOS_SIGN_APP_IDENTITY:-}" ]; then
    codesign --force --timestamp --sign "$MACOS_SIGN_APP_IDENTITY" "$DMG"
    if [ -n "${APPLE_ID:-}" ]; then
        xcrun notarytool submit "$DMG" --apple-id "$APPLE_ID" --password "$APPLE_APP_PASSWORD" \
            --team-id "$APPLE_TEAM_ID" --wait
        xcrun stapler staple "$DMG"
    fi
fi

test -f "$DMG" || { echo "DMG was not created"; exit 1; }
echo "Created $DMG"

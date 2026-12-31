#!/usr/bin/env bash
set -euo pipefail
version=$1
stage=build/dmg
app="$stage/Alien Studio.app"
mkdir -p "$stage" dist
ditto "build/AlienStudio_artefacts/Release/Alien Studio.app" "$app"
ln -s /Applications "$stage/Applications"
cp LICENSE THIRD_PARTY_NOTICES.md "$app/Contents/Resources/"
test -d "$app/Contents/Resources/Starter Pack"
test -d "$app/Contents/Resources/Documentation"
for binary in "Alien Studio" AlienPluginWorker; do
    lipo "$app/Contents/MacOS/$binary" -verify_arch arm64 x86_64
done
# Local release builds can use an installed Developer ID and notarytool profile.
identity=${MAC_SIGN_IDENTITY:--}
options=(--force --sign "$identity")
if [[ "$identity" != "-" ]]; then
    options+=(--timestamp --options runtime --entitlements packaging/macos/host.plist)
fi
codesign "${options[@]}" "$app/Contents/MacOS/AlienPluginWorker"
codesign "${options[@]}" "$app"
codesign --verify --deep --strict "$app"
dmg="dist/AlienStudio-$version-macos-universal.dmg"
hdiutil create -volname "Alien Studio" -srcfolder "$stage" -format UDZO "$dmg"
if [[ "$identity" != "-" ]]; then
    codesign --timestamp --sign "$identity" "$dmg"
    xcrun notarytool submit "$dmg" --keychain-profile "${MAC_NOTARY_PROFILE:?}" --wait
    xcrun stapler staple "$dmg"
fi
hdiutil verify "$dmg"

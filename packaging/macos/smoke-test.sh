#!/usr/bin/env bash
# Exercise the real packaging tools on a tiny universal bundle before compiling JUCE.
set -euo pipefail
root=$PWD
scratch=$(mktemp -d)
cd "$scratch"
cp "$root/LICENSE" "$root/THIRD_PARTY_NOTICES.md" .
contents="build/AlienStudio_artefacts/Release/Alien Studio.app/Contents"
mkdir -p "$contents/MacOS" "$contents/Resources/Starter Pack" "$contents/Resources/Documentation"
cat > "$contents/Info.plist" <<'PLIST'
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>org.alienstudio.packagetest</string>
<key>CFBundleExecutable</key><string>Alien Studio</string>
<key>CFBundlePackageType</key><string>APPL</string>
</dict></plist>
PLIST
echo 'int main(void) { return 0; }' > main.c
clang -arch arm64 -arch x86_64 main.c -o "$contents/MacOS/Alien Studio"
cp "$contents/MacOS/Alien Studio" "$contents/MacOS/AlienPluginWorker"
MAC_SIGN_IDENTITY=- bash "$root/packaging/macos/package.sh" 0.0.0.1
test -s dist/AlienStudio-0.0.0.1-macos-universal.dmg

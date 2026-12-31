#!/usr/bin/env bash
set -euo pipefail
umask 022
version=$1
dir=$PWD/build/linux-packages
appdir=$dir/AlienStudio.AppDir
cmake -S packaging/linux -B "$dir" -DALIEN_VERSION="$version" \
    -DAPP_DIR="$PWD/build/AlienStudio_artefacts/Release"
mkdir -p dist
cpack --config "$dir/CPackConfig.cmake" -G DEB -B "$PWD/dist"
cpack --config "$dir/CPackConfig.cmake" -G RPM -B "$PWD/dist"
dpkg-deb --info dist/*.deb
rpm -qpR dist/*.rpm
cmake --install "$dir" --prefix "$appdir/usr"
cd "$appdir"
ln -s usr/lib/alienstudio/alienstudio AppRun
ln -s usr/share/applications/alienstudio.desktop .
ln -s usr/share/pixmaps/alienstudio.png .
cd - >/dev/null
tool=$dir/appimagetool
curl -fsSL --retry 3 https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage -o "$tool"
echo "ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0  $tool" | sha256sum -c -
chmod +x "$tool"
output="$PWD/dist/AlienStudio-$version-linux-x86_64.AppImage"
ARCH=x86_64 "$tool" --appimage-extract-and-run "$appdir" "$output"
cd "$dir"
"$output" --appimage-extract >/dev/null
test -x squashfs-root/AppRun
test -x squashfs-root/usr/lib/alienstudio/AlienPluginWorker

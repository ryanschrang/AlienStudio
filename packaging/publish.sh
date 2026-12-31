#!/usr/bin/env bash
set -euo pipefail
files=("AlienStudio-Setup-$VERSION.exe" "AlienStudio-DJ-Setup-$VERSION.exe"
       "AlienStudio-$VERSION-macos-universal.dmg" "AlienStudio-$VERSION-linux-x86_64."{AppImage,deb,rpm})
for file in "${files[@]}"; do test -s "$file"; done
# The same files again without the version, so a link such as releases/download/nightly/AlienStudio-Setup.exe or
# releases/latest/download/AlienStudio-Setup.exe always gives the newest build.
for file in "${files[@]}"; do
  fixed=${file/-$VERSION/}
  cp "$file" "$fixed"
  files+=("$fixed")
done
sha256sum "${files[@]}" > SHA256SUMS.txt
if [[ "$GITHUB_REF_TYPE" == tag ]]; then
  [[ "$GITHUB_REF_NAME" == "v$VERSION" ]] || { echo "Tag must be v$VERSION, the version of the tagged commit"; exit 1; }
  gh release create "$GITHUB_REF_NAME" --verify-tag --draft --generate-notes \
    --title "Alien Studio $VERSION" "${files[@]}" SHA256SUMS.txt
  exit
fi
notes="Experimental build $VERSION from $GITHUB_SHA. Back up projects before installing. Windows installers are unsigned. The Mac app is ad-hoc signed and unnotarized."
if gh release view nightly >/dev/null 2>&1; then
  gh release upload nightly "${files[@]}" SHA256SUMS.txt --clobber
  gh api -X PATCH "repos/$GH_REPO/git/refs/tags/nightly" -f sha="$GITHUB_SHA" -F force=true
  gh release edit nightly --prerelease --title "Alien Studio nightly $VERSION" --notes "$notes"
  gh release view nightly --json assets -q '.assets[].name' | while read -r old; do
    case "$old" in
      AlienStudio-*.exe|AlienStudio-*.dmg|AlienStudio-*.AppImage|AlienStudio-*.deb|AlienStudio-*.rpm)
        if [[ " ${files[*]} " != *" $old "* ]]; then gh release delete-asset nightly "$old" -y; fi ;;
    esac
  done
else
  gh release create nightly --target "$GITHUB_SHA" --prerelease --title "Alien Studio nightly $VERSION" \
    --notes "$notes" "${files[@]}" SHA256SUMS.txt
fi

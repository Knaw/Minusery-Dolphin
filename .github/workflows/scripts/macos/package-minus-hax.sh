#!/bin/bash
# Makes one app for Intel and Apple silicon out of two, and packs it as a portable folder.
# Usage: package-minus-hax.sh <Intel app> <Apple silicon app> <output zip>
set -euo pipefail

intel="$1"
arm="$2"
zip="$(cd "$(dirname "$3")" && pwd)/$(basename "$3")"
source_dir="$(cd "$(dirname "$0")/../../../.." && pwd)"
folder="Brawl Minus Dolphin for Mac"
app="$folder/Dolphin Minus Hax.app"

rm -rf "$folder"
mkdir "$folder"
cp -R "$intel" "$app"

# The libraries that come with it are universal already.
find "$app" -type f | while read -r file; do
  file -b "$file" | grep -q "Mach-O" || continue
  other="$arm/${file#"$app"/}"
  if [ "$(lipo -archs "$file")" = x86_64 ]; then
    lipo -create "$file" "$other" -output "$file.new"
    chmod 755 "$file.new"
    mv "$file.new" "$file"
  fi
  lipo "$file" -verify_arch x86_64 arm64 || { echo "$file isn't universal"; exit 1; }
  if otool -L "$file" | tail -n +2 | grep -E "^\s+/" | grep -vE "/usr/lib/|/System/|architecture"; then
    echo "$file needs libraries that other Macs don't have"
    exit 1
  fi
done

# The Minus Hax tab installs these files.
git -C "$source_dir" ls-files Data/Sys/MinusHax Data/Sys/NetplaySave | while read -r file; do
  cmp "$source_dir/$file" "$app/Contents/Resources/${file#Data/}"
done
echo "The files for the Minus Hax tab are in the app"

# An ad-hoc signature. Apple silicon doesn't run programs without one.
"$source_dir/Tools/mac-codesign.sh" -e "$source_dir/Source/Core/DolphinQt/DolphinEmu.entitlements" \
  - "$app"
codesign --verify --deep --strict --verbose=2 "$app"

touch "$folder/portable.txt"
cp "$source_dir/.github/workflows/scripts/macos/minus-hax-readme.txt" "$folder/Read me first.txt"

rm -f "$zip"
ditto -c -k --sequesterRsrc --keepParent "$folder" "$zip"

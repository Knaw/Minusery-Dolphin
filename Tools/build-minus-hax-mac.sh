#!/bin/bash
# Builds Dolphin with the Minus Hax tab and replays on this Mac, for this Mac.
#
#   bash Tools/build-minus-hax-mac.sh
#
# It needs Apple's Command Line Tools and Homebrew, and installs a few build packages with Homebrew.
# Everything else stays in ~/brawl-minus-build. The app goes to ~/Brawl Minus Dolphin for Mac.
# If files can't be saved in the home folder, both go in /Users/Shared instead. To use another
# folder, set MINUS_FOLDER to it. Its path can't have spaces.
# Running it again updates the app and leaves the User folder next to it alone.
set -euo pipefail

BRANCH="${MINUS_BRANCH:-claude/project-thread-wbezry}"
REPOSITORY="https://github.com/Knaw/Minusery-Dolphin.git"
PACKAGES=(cmake ninja qtbase qtsvg molten-vk)

say() { printf '\n==> %s\n' "$*"; }
stop() { printf '\nSTOPPED: %s\n' "$*" >&2; exit 1; }

can_write() {
  local test_file="$1/.brawl-minus-test"
  mkdir -p "$1" 2>/dev/null && (echo test > "$test_file") 2>/dev/null && rm -f "$test_file"
}

choose_folder() {
  local base="" candidate
  for candidate in ${MINUS_FOLDER:+"$MINUS_FOLDER"} "$HOME" /Users/Shared; do
    # Not all of the build files can handle spaces.
    if [ -z "$base" ] && [ "${candidate/ /}" = "$candidate" ] && can_write "$candidate"; then
      base="$candidate"
    fi
  done
  [ -n "$base" ] || stop "Files can't be saved in $HOME or in /Users/Shared. Set MINUS_FOLDER to a folder that works."

  WORK="$base/brawl-minus-build"
  RESULT="$base/Brawl Minus Dolphin for Mac"
  APP="$RESULT/Dolphin Minus Hax.app"
  LOG="$WORK/build.log"
  can_write "$WORK" && can_write "$RESULT" || stop "Files can't be saved in $WORK or $RESULT."

  if ! can_write "$HOME"; then
    # Homebrew and git keep files there too.
    say "Files can't be saved in $HOME, so this uses $base"
    export HOMEBREW_CACHE="$WORK/homebrew" HOMEBREW_LOGS="$WORK/homebrew-logs"
  fi
}

main() {
  [ "$(uname -s)" = Darwin ] || stop "This script only works on a Mac."
  if [ "$(uname -m)" = x86_64 ] && [ "$(sysctl -n hw.optional.arm64 2>/dev/null || true)" = 1 ]; then
    stop "Terminal is running under Rosetta. Select Terminal in Finder, choose File > Get Info, turn off \"Open using Rosetta\", and open Terminal again."
  fi

  if ! xcode-select -p >/dev/null 2>&1 || ! xcrun --find clang >/dev/null 2>&1; then
    xcode-select --install >/dev/null 2>&1 || true
    stop "Apple's Command Line Tools are missing. A window to install them should have opened. Run this again when that is done."
  fi

  local brew=""
  for candidate in /opt/homebrew/bin/brew /usr/local/bin/brew; do
    if [ -z "$brew" ] && [ -x "$candidate" ]; then brew="$candidate"; fi
  done
  [ -n "$brew" ] || stop "Homebrew is missing. Install it with the command on https://brew.sh, then run this again."
  export PATH="$(dirname "$brew"):$PATH" HOMEBREW_NO_INSTALL_CLEANUP=1

  choose_folder
  local free_gb
  free_gb=$(($(df -k "$WORK" | awk 'NR == 2 { print $4 }') / 1048576))
  [ "$free_gb" -ge 10 ] || stop "This needs about 10 GB of free disk space, and there are $free_gb GB."

  say "Installing build packages"
  local package
  for package in "${PACKAGES[@]}"; do
    "$brew" list --formula "$package" >/dev/null 2>&1 || "$brew" install "$package"
  done

  say "Downloading the source"
  local source="$WORK/source"
  if [ ! -d "$source/.git" ]; then
    git init -q "$source"
    git -C "$source" remote add origin "$REPOSITORY"
  fi
  git -C "$source" fetch -q --depth 1 origin "$BRANCH"
  git -C "$source" checkout -q --force --detach FETCH_HEAD
  git -C "$source" submodule --quiet sync --recursive
  git -C "$source" submodule --quiet update --init --recursive --depth 1 --jobs 8 --force

  local qt svg vulkan
  qt="$("$brew" --prefix qtbase)"
  svg="$("$brew" --prefix qtsvg)"
  vulkan="$("$brew" --prefix molten-vk)"

  {
    echo "macOS $(sw_vers -productVersion), $(uname -m), $(xcrun clang --version | head -1)"
    echo "SDK $(xcrun --show-sdk-version)"
    "$brew" list --versions "${PACKAGES[@]}"
    git -C "$source" log -1 --format='%H %s'
  } > "$LOG" 2>&1

  say "Preparing the build"
  # Homebrew's packages are made for this version of macOS, so the app is too.
  cmake -S "$source" -B "$WORK/build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$(sw_vers -productVersion | cut -d. -f1).0" \
    -DCMAKE_PREFIX_PATH="$qt;$svg;$vulkan" \
    -DQT_ADDITIONAL_PACKAGES_PREFIX_PATH="$svg" \
    -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
    -DUSE_SYSTEM_LIBS=OFF \
    -DUSE_SYSTEM_BZIP2=ON \
    -DUSE_SYSTEM_CURL=ON \
    -DUSE_SYSTEM_ICONV=ON \
    -DUSE_BUNDLED_MOLTENVK=OFF \
    -DMACOS_CODE_SIGNING=OFF \
    -DENABLE_AUTOUPDATE=OFF \
    -DENABLE_CLI_TOOL=OFF \
    -DENABLE_LLVM=OFF \
    -DENABLE_NOGUI=OFF \
    -DENABLE_TESTS=OFF \
    -DENCODE_FRAMEDUMPS=OFF >> "$LOG" 2>&1 || failed "Preparing the build failed."

  say "Building. This can take 10 to 40 minutes, and the Mac will be busy."
  local built="$WORK/build/Binaries/DolphinQt.app"
  # Homebrew's files are read-only, and so are the copies in the app.
  [ ! -d "$built" ] || chmod -R u+w "$built"
  # Shows the progress, and keeps the whole output in the log.
  caffeinate -i ninja -C "$WORK/build" project-plus-dolphin 2>&1 | tee -a "$LOG" |
    awk '/^\[[0-9]+\/[0-9]+\]/ { printf "\r%s   ", $1; fflush() }' || { echo; failed "The build failed."; }
  echo

  say "Putting the app together"
  # The Minus Hax tab installs these files.
  git -C "$source" ls-files Data/Sys/MinusHax Data/Sys/NetplaySave | while read -r file; do
    cmp "$source/$file" "$built/Contents/Resources/${file#Data/}" || exit 1
  done >> "$LOG" 2>&1 || failed "Files for the Minus Hax tab are missing in the app."
  chmod -R u+w "$built"
  bash "$source/Tools/mac-codesign.sh" \
    -e "$source/Source/Core/DolphinQt/DolphinEmu.entitlements" - "$built" >> "$LOG" 2>&1 ||
    failed "Signing the app failed."
  codesign --verify --deep --strict "$built" >> "$LOG" 2>&1 || failed "The signature isn't valid."
  "$built/Contents/MacOS/DolphinQt" --version >> "$LOG" 2>&1 || failed "The app was built, but it doesn't start."

  rm -rf "$APP"
  ditto "$built" "$APP"
  touch "$RESULT/portable.txt"

  say "Done: $APP"
  cat <<TEXT
Before you open it:
  1. Copy the User and Match Settings folders from the Windows version into
     $RESULT
     next to the app. Leave portable.txt there.
  2. Open the app. In Settings > Paths, choose the ISO and the game folder again, because folders
     that start with C:\\ don't exist on a Mac. In Settings > Wii, check the SD card path and the
     SD sync folder. In Settings > Graphics, choose Metal. Set up your controller again.

The app needs the Homebrew packages, so it only works on this Mac. If it stops opening after a
Homebrew update, run this script again.
TEXT
  open "$RESULT"
}

failed() {
  {
    echo
    echo "The errors, or else the end of the log:"
    grep -nE "error:|CMake Error|ld: |FAILED:" "$LOG" | head -20 || tail -30 "$LOG"
  } >&2
  stop "$1 Please send this file: $LOG"
}

main "$@"

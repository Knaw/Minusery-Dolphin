#!/bin/bash
# Opens the packed app, takes screenshots of our windows and runs the launcher (without a game).
# Usage: smoke-test-minus-hax.sh <zip> <folder for the results>
set -uo pipefail

work="$(mktemp -d)"
out="$(mkdir -p "$2" && cd "$2" && pwd)"
source_dir="$(cd "$(dirname "$0")/../../../.." && pwd)"
ditto -x -k "$1" "$work"
folder="$work/Brawl Minus Dolphin for Mac"
program="$folder/Dolphin Minus Hax.app/Contents/MacOS/DolphinQt"
user="$folder/User"
failed=0

# Made-up codes, enough for the Minus Hax tab to have something to show.
codes="$user/Load/WiiSDSync/Minusery"
mkdir -p "$codes/Source/codes/Extras" "$user/Config" "$user/Logs"
printf '[Analytics]\nPermissionAsked = True\nEnabled = False\n' > "$user/Config/Dolphin.ini"
printf '[Options]\nVerbosity = 4\nWriteToFile = True\n[Logs]\nBOOT = True\nCORE = True\nOSREPORT = True\n' \
  > "$user/Config/Logger.ini"
printf '\x00\xd0\xc0\xde\x00\xd0\xc0\xde\xf0\x00\x00\x00\x00\x00\x00\x00' > "$codes/RSBE01.GCT"
printf 'Main\n* C2683154 00000001\n* 60000000 00000000\n!Random: Disable Test A\n* 0457FE30 524E4F46\nRandom: Disable Test B\n* 0457FE48 524E4F46\n' \
  > "$codes/Source/codes/Extras/RandomSelect.asm"
cp -R "$source_dir/Data/user/Launcher" "$source_dir/Data/user/GameSettings" "$user/"

screenshot() { screencapture -x "$out/$1.png" || echo "No screenshot of $1"; }
key() { osascript -e "tell application \"System Events\" to $1" || echo "Could not press: $1"; }
check_running() {
  if kill -0 "$pid" 2>/dev/null; then echo "OK: $1"; else echo "FAILED: $1"; failed=1; fi
}

"$program" > "$out/window.log" 2>&1 &
pid=$!
sleep 15
check_running "the app opened and stayed open"
key "set frontmost of (first process whose unix id is $pid) to true"
screenshot 1-main
key 'keystroke "," using command down'
sleep 4
key 'key code 119'  # End, to the last page
sleep 3
screenshot 2-minus-hax
check_running "the settings opened"
kill "$pid"; sleep 3; kill -9 "$pid" 2>/dev/null
[ -d "$user/Cache" ] || [ -d "$user/ResourcePacks" ] || { echo "FAILED: not using the User folder next to the app"; failed=1; }

for backend in Null Metal; do
  rm -f "$user/Logs/dolphin.log"
  "$program" -b -e "$user/Launcher/Minus Launcher.dol" -v "$backend" > "$out/launcher-$backend.log" 2>&1 &
  pid=$!
  sleep 20
  screenshot "3-launcher-$backend"
  check_running "the launcher runs with $backend"
  kill "$pid"; sleep 4; kill -9 "$pid" 2>/dev/null
  cp "$user/Logs/dolphin.log" "$out/dolphin-$backend.log" 2>/dev/null
done
cp ~/Library/Logs/DiagnosticReports/DolphinQt* "$out/" 2>/dev/null
exit $failed

#!/usr/bin/env bash
# Offline local app build. No device activation or dependency installation.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
native="$root/build/console-native"
output="$root/build/console"
open_app=false
while [[ $# -gt 0 ]]; do
  case "$1" in
    --open) open_app=true; shift ;;
    --output-dir)
      if [[ $# -lt 2 || -z "$2" || "$2" == --* ]]; then
        echo "--output-dir requires a directory" >&2
        exit 2
      fi
      output="$2"
      shift 2
      ;;
    *)
      echo "Usage: bash tools/build_console.sh [--open] [--output-dir directory]" >&2
      exit 2
      ;;
  esac
done
# An alternate output lets a new build be reviewed without replacing the app
# bundle of a running performance. Quit the old app before opening the new one.
app="$output/MAM Console.app"
mkdir -p "$output/module-cache" "$app/Contents/MacOS"
cmake -S "$root" -B "$native" -G Ninja \
  -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 \
  -DMAM_WARNINGS_AS_ERRORS=ON -DBUILD_TESTING=OFF \
  -DMAM_ENABLE_ASAN=OFF -DMAM_ENABLE_UBSAN=OFF -DMAM_ENABLE_TSAN=OFF -DMAM_ENABLE_LTO=OFF
cmake --build "$native" --target mam_console_bridge --parallel 4
sdk="$(xcrun --sdk macosx --show-sdk-path)"
xcrun swiftc -swift-version 6 -parse-as-library -O -warnings-as-errors \
  -sdk "$sdk" -target "$(uname -m)-apple-macosx14.0" \
  -module-cache-path "$output/module-cache" \
  -import-objc-header "$root/apps/macos/bridge/MAMBridge.h" \
  "$root"/apps/macos/*.swift \
  -L "$native" -lmam_console_bridge -lmam_live_platform -lmam_live_core \
  -lmam_hardware -lmam_midi_report -lmam_midi_client -lmam_midi -lc++ \
  -framework AudioToolbox -framework AudioUnit -framework CoreAudio \
  -framework CoreMIDI -framework CoreFoundation \
  -o "$app/Contents/MacOS/MAMConsole"
cp "$root/apps/macos/Info.plist" "$app/Contents/Info.plist"
/usr/bin/codesign --force --sign - "$app"
printf '\nBuilt: %s\nAudio starts only when you press Start in the app.\n' "$app"
if [[ "$open_app" == true ]]; then open "$app"; fi

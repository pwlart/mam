#!/usr/bin/env bash
# Offline local app build. No device activation or dependency installation.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
native="$root/build/console-native"
output="$root/build/console"
open_app=false
release=false
output_explicit=false
while [[ $# -gt 0 ]]; do
  case "$1" in
    --open) open_app=true; shift ;;
    --release) release=true; shift ;;
    --output-dir)
      if [[ $# -lt 2 || -z "$2" || "$2" == --* ]]; then
        echo "--output-dir requires a directory" >&2
        exit 2
      fi
      output="$2"
      output_explicit=true
      shift 2
      ;;
    *)
      echo "Usage: bash tools/build_console.sh [--release] [--open] [--output-dir directory]" >&2
      exit 2
      ;;
  esac
done
build_type=RelWithDebInfo
native_lto=OFF
swift_optimization=(-O)
if [[ "$release" == true ]]; then
  native="$root/build/console-native-release"
  if [[ "$output_explicit" == false ]]; then output="$root/build/console-release"; fi
  build_type=Release
  native_lto=ON
  swift_optimization+=(-whole-module-optimization)
fi
# An alternate output lets a new build be reviewed without replacing the app
# bundle of a running performance. Quit the old app before opening the new one.
app="$output/MAM Console.app"
mkdir -p "$output/module-cache"
work="$(mktemp -d "$output/.console-build.XXXXXX")"
stage="$work/MAM Console.app"
backup=""
cleanup() {
  if [[ -n "$backup" && -d "$backup" && ! -e "$app" ]]; then mv "$backup" "$app"; fi
  rm -rf "$work"
}
trap cleanup EXIT
mkdir -p "$stage/Contents/MacOS" "$stage/Contents/Resources"
cmake -DSOURCE_DIR="$root" -DOUTPUT="$work/source-before.txt" \
  -P "$root/cmake/ConsoleSourceFingerprint.cmake"
cmake -S "$root" -B "$native" -G Ninja \
  -DCMAKE_BUILD_TYPE="$build_type" -DCMAKE_OSX_DEPLOYMENT_TARGET=14.0 \
  -DMAM_WARNINGS_AS_ERRORS=ON -DBUILD_TESTING=OFF \
  -DMAM_ENABLE_ASAN=OFF -DMAM_ENABLE_UBSAN=OFF -DMAM_ENABLE_TSAN=OFF -DMAM_ENABLE_LTO="$native_lto"
cmake --build "$native" --target mam_console_bridge --parallel 4
version="$(cat "$native/generated/ConsoleProjectVersion.txt")"
swift_version="$(xcrun swiftc --version)"
identity_args=(-DSOURCE_DIR="$root" -DVERSION="$version" -DCOMPILER_ID=Swift
  -DCOMPILER_VERSION="$swift_version" -DBUILD_TYPE=Release -DLANGUAGE=Swift
  -DCOMPONENT=console -DSOURCE_FINGERPRINT="$(cat "$work/source-before.txt")"
  -DASAN=OFF -DUBSAN=OFF -DTSAN=OFF -DLTO=OFF)
cmake "${identity_args[@]}" -DOUTPUT="$work/ConsoleBuildIdentity.hpp" \
  -DJSON_OUTPUT="$stage/Contents/Resources/ConsoleBuildInfo.json" \
  -P "$root/cmake/GenerateBuildIdentity.cmake"
sdk="$(xcrun --sdk macosx --show-sdk-path)"
xcrun swiftc -swift-version 6 -parse-as-library "${swift_optimization[@]}" -warnings-as-errors \
  -sdk "$sdk" -target "$(uname -m)-apple-macosx14.0" \
  -module-cache-path "$output/module-cache" \
  -import-objc-header "$root/apps/macos/bridge/MAMBridge.h" \
  "$root"/apps/macos/*.swift \
  -L "$native" -lmam_console_bridge -lmam_live_platform -lmam_live_core \
  -lmam_hardware -lmam_midi_report -lmam_midi_client -lmam_midi -lmam_io -lc++ \
  -framework AudioToolbox -framework AudioUnit -framework CoreAudio \
  -framework CoreMIDI -framework CoreFoundation -framework CoreServices \
  -o "$stage/Contents/MacOS/MAMConsole"
cmake -DSOURCE_DIR="$root" -DOUTPUT="$work/source-after.txt" \
  -P "$root/cmake/ConsoleSourceFingerprint.cmake"
cmake "${identity_args[@]}" -DOUTPUT="$work/ConsoleBuildIdentityAfter.hpp" \
  -DJSON_OUTPUT="$work/ConsoleBuildInfoAfter.json" \
  -P "$root/cmake/GenerateBuildIdentity.cmake"
if ! cmp -s "$work/source-before.txt" "$work/source-after.txt" || \
   ! cmp -s "$stage/Contents/Resources/ConsoleBuildInfo.json" "$work/ConsoleBuildInfoAfter.json"; then
  echo "Source or repository identity changed during the console build. Existing app retained; build again after edits finish." >&2
  exit 1
fi
cp "$root/apps/macos/Info.plist" "$stage/Contents/Info.plist"
/usr/libexec/PlistBuddy -c "Set :CFBundleShortVersionString $version" "$stage/Contents/Info.plist"
/usr/bin/codesign --force --sign - "$stage"
/usr/bin/codesign --verify --strict "$stage"
# Publish only a complete, self-consistent bundle. The caller must quit an old
# app first; --output-dir can keep a running bundle at a separate path.
if [[ -e "$app" ]]; then backup="$work/previous.app"; mv "$app" "$backup"; fi
mv "$stage" "$app"
printf '\nBuilt: %s\nAudio starts only when you press Start in the app.\n' "$app"
if [[ "$open_app" == true ]]; then open "$app"; fi

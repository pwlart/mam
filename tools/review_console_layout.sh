#!/usr/bin/env bash
# Render the SwiftUI workspaces against generated state, without device services.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
if [[ $# != 1 ]]; then echo "Usage: bash tools/review_console_layout.sh NEW_OUTPUT_DIRECTORY" >&2; exit 2; fi
mkdir -- "$1"
work="$(cd "$1" && pwd)"
mkdir "$work/module-cache"
app="$root/apps/macos"
xcrun swiftc -swift-version 6 -warnings-as-errors -parse-as-library \
  -target "$(uname -m)-apple-macosx14.0" -module-cache-path "$work/module-cache" \
  "$app"/Console*.swift "$app/tests/ConsoleStateFixtures.swift" \
  "$app/tests/VisualizationFixtures.swift" "$app/tests/ConsoleLayoutReview.swift" \
  -o "$work/review"
"$work/review" "$work"

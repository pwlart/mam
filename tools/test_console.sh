#!/usr/bin/env bash
# Generated Swift model fixtures. No app launch, device calls or downloads.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
work="$root/build/console-model-tests"
mkdir -p "$work/module-cache"
flags=(-swift-version 6 -warnings-as-errors -parse-as-library
  -target "$(uname -m)-apple-macosx14.0" -module-cache-path "$work/module-cache")
xcrun swiftc "${flags[@]}" "$root/apps/macos/ConsoleTypes.swift" "$root/apps/macos/ConsoleControllerData.swift" "$root/apps/macos/ConsoleControllerMap.swift" "$root/apps/macos/ConsoleDocumentFile.swift" "$root/apps/macos/ConsoleDiagnostics.swift" "$root/apps/macos/ConsoleVisualizationData.swift" "$root/apps/macos/tests/VisualizationFixtures.swift" \
  "$root/apps/macos/tests/ConsoleModelTests.swift" -o "$work/value-tests"
"$work/value-tests"
xcrun swiftc "${flags[@]}" "$root/apps/macos/ConsoleTypes.swift" "$root/apps/macos/ConsoleControllerData.swift" "$root/apps/macos/ConsoleControllerMap.swift" "$root/apps/macos/ConsoleDocumentFile.swift" "$root/apps/macos/ConsoleDiagnostics.swift" "$root/apps/macos/ConsoleVisualizationData.swift" "$root/apps/macos/tests/VisualizationFixtures.swift" \
  "$root/apps/macos/ConsoleMIDILearn.swift" "$root/apps/macos/ConsoleBackend.swift" "$root/apps/macos/ConsoleModel.swift" \
  "$root/apps/macos/tests/ConsoleStateFixtures.swift" "$root/apps/macos/tests/ConsoleLearnTests.swift" "$root/apps/macos/tests/ConsoleStateTests.swift" -o "$work/state-tests"
"$work/state-tests"

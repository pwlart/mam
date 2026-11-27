#!/usr/bin/env bash
# Open one existing Release candidate without building or starting playback.
set -u
repo_dir="$(cd -- "$(dirname -- "$0")/.." && pwd)" || exit 1
if [[ $# -gt 1 ]]; then
  printf 'Usage: MAM_RELEASE.command [APP_PATH]\n' >&2
  exit 2
fi
result=0
bash "$repo_dir/tools/console.sh" open "${1:-$repo_dir/build/console-release/MAM Console.app}" || result=$?
if [[ "$result" -ne 0 && -t 0 ]]; then
  printf '\nPress Return to close.\n'
  IFS= read -r || true
fi
exit "$result"

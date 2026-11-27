#!/usr/bin/env bash
# Read-only discovery and optional timed MIDI-input monitoring.
set -u
repo_dir="$(cd -- "$(dirname -- "$0")/.." && pwd)" || exit 1
if [[ $# != 0 ]]; then
  printf 'Usage: MAM_HARDWARE.command\n' >&2
  exit 2
fi
result=0
bash "$repo_dir/tools/check_hardware.sh" || result=$?
if [[ -t 0 ]]; then
  printf '\nPress Return to close this hardware check.\n'
  IFS= read -r || true
fi
exit "$result"

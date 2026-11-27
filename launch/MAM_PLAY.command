#!/usr/bin/env bash
# Explicit interactive MIDI-to-audio session; never called by console open.
set -u
repo_dir="$(cd -- "$(dirname -- "$0")/.." && pwd)" || exit 1
result=0
bash "$repo_dir/tools/play_midi.sh" "$@" || result=$?
if [[ -t 0 ]]; then
  printf '\nPress Return to close this keyboard session.\n'
  IFS= read -r || true
fi
exit "$result"

#!/usr/bin/env bash
# Interactive, read-only hardware check. No audio playback or MIDI output.
set -u
set -o pipefail

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd) || exit 1
binary="$repo_dir/build/default/mam"
if [[ ! -x "$binary" ]]; then
  printf 'Build MAM first in %s:\n  cmake --preset default\n  cmake --build --preset default --parallel 3\n' "$repo_dir" >&2
  exit 1
fi
mkdir -p "$repo_dir/build/hardware-checks" || exit 1
report_dir=$(mktemp -d "$repo_dir/build/hardware-checks/check-XXXXXXXX") || exit 1
printf 'Read-only audio/MIDI check. No playback or MIDI transmission.\nReports: %s\n\n' "$report_dir"
"$binary" --build-info > "$report_dir/build-info.json" || exit 1
inventory_result=0
"$binary" hardware list > "$report_dir/inventory.json" 2> "$report_dir/inventory.stderr" || inventory_result=$?
cat "$report_dir/inventory.json"
cat "$report_dir/inventory.stderr" >&2
if [[ "$inventory_result" -ne 0 ]]; then
  printf '\nDiscovery is incomplete (exit %s). Read the reported errors; available sources may still be monitored.\n' "$inventory_result"
fi
printf '\nFor DIN MIDI, select the UR22C input source, not an Xboard USB endpoint.\n'
printf 'Enter its exact source unique_id from the MIDI sources above, or press Return to finish: '
IFS= read -r source_id || exit "$inventory_result"
if [[ -z "$source_id" ]]; then
  exit "$inventory_result"
fi
printf '\nA 30-second input capture will start. Play keys softly/firmly, release them,\npress for aftertouch, move both wheels and turn the knobs. Ctrl-C stops early.\n'
monitor_result=0
"$binary" hardware midi-monitor --source-id "$source_id" --seconds 30 \
  2> "$report_dir/midi.stderr" | tee -i "$report_dir/midi.jsonl" || monitor_result=$?
cat "$report_dir/midi.stderr" >&2
printf '\nSaved local report: %s\nMonitor exit: %s\n' "$report_dir" "$monitor_result"
exit "$monitor_result"

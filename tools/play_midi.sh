#!/usr/bin/env bash
# Explicit, short MIDI-to-audio session. Creates local diagnostic logs only.
set -u
set -o pipefail

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd) || exit 1
binary="$repo_dir/build/default/mam"
if [[ ! -x "$binary" ]]; then
  printf 'Build MAM first in %s:\n  cmake --preset default\n  cmake --build --preset default --parallel 3\n' "$repo_dir" >&2
  exit 1
fi
mkdir -p "$repo_dir/build/live-midi-checks" || exit 1
report_dir=$(mktemp -d "$repo_dir/build/live-midi-checks/play-XXXXXXXX") || exit 1
printf 'Live MIDI acid voice: this check plays audio for up to 60 seconds.\n'
printf 'Software gain is -18 dB. Start with your interface output volume low.\n'
printf 'Reports: %s\n\n' "$report_dir"
"$binary" --build-info > "$report_dir/build-info.json" || exit 1
inventory_result=0
"$binary" hardware list > "$report_dir/inventory.json" 2> "$report_dir/inventory.stderr" || inventory_result=$?
cat "$report_dir/inventory.json"
cat "$report_dir/inventory.stderr" >&2
if [[ "$inventory_result" -ne 0 ]]; then
  printf '\nDiscovery is incomplete (exit %s). Resolve the reported errors before playback.\n' "$inventory_result" >&2
  exit "$inventory_result"
fi
printf '\nEnter the audio output device id (not its uid), or Return to cancel: '
IFS= read -r output_id || exit 0
[[ -n "$output_id" ]] || exit 0
printf 'Enter the MIDI source unique_id. After Return, the session starts; empty cancels: '
IFS= read -r source_id || exit 0
[[ -n "$source_id" ]] || exit 0
printf '\nChannel 1, monophonic acid. Play/release keys; pitch wheel bends +/-2 semitones.\n'
printf 'CC1 shapes filter envelope, CC74 cutoff, CC71 resonance. Ctrl-C stops.\n'
result=0
"$binary" live midi --source-id "$source_id" --output-device-id "$output_id" \
  --seconds 60 --channel 1 --gain-db -18 \
  2> "$report_dir/live.stderr" | tee -i "$report_dir/live.jsonl" || result=$?
cat "$report_dir/live.stderr" >&2
printf '\nSaved local report: %s\nSession exit: %s\n' "$report_dir" "$result"
exit "$result"

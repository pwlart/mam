#!/usr/bin/env bash
# Explicit, short MIDI-to-audio session. Creates local diagnostic logs only.
set -u
set -o pipefail

repo_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd) || exit 1
binary="$repo_dir/build/default/mam"
usage() {
  printf '%s\n' \
    'Usage: bash tools/play_midi.sh [--cutoff-cc N] [--resonance-cc N] [--env-mod-cc N]' \
    'Defaults: cutoff CC74, resonance CC71, filter-envelope amount CC1.' \
    'Routes must be distinct integers 0..119, excluding sustain CC64.' \
    'Return accepts the detected audio/MIDI defaults; q cancels. Playback lasts 60 seconds.'
}
if [[ "$#" == 1 && ( "$1" == --help || "$1" == -h ) ]]; then
  usage
  exit 0
fi
cutoff_cc=74; resonance_cc=71; env_mod_cc=1; seen_controls=0
while (( $# )); do
  option=$1
  case "$option" in
    --cutoff-cc) flag=1 ;;
    --resonance-cc) flag=2 ;;
    --env-mod-cc) flag=4 ;;
    *) printf 'Unknown launcher option: %s\n' "$option" >&2; usage >&2; exit 2 ;;
  esac
  if ((seen_controls & flag)); then
    printf 'Duplicate launcher option: %s\n' "$option" >&2
    exit 2
  fi
  seen_controls=$((seen_controls | flag))
  if (( $# < 2 )); then
    printf 'Missing value for %s\n' "$option" >&2
    exit 2
  fi
  value=$2
  if [[ ! "$value" =~ ^[0-9]+$ ]]; then
    printf '%s requires an integer 0..119, excluding sustain CC64.\n' "$option" >&2
    exit 2
  fi
  # Strip leading zeros before bounded base-10 conversion; never evaluate raw input.
  digits=${value#"${value%%[!0]*}"}; digits=${digits:-0}
  if (( ${#digits} > 3 )); then
    printf '%s requires an integer 0..119, excluding sustain CC64.\n' "$option" >&2
    exit 2
  fi
  number=$((10#$digits))
  if ((number > 119 || number == 64)); then
    printf '%s requires an integer 0..119, excluding sustain CC64.\n' "$option" >&2
    exit 2
  fi
  case "$option" in
    --cutoff-cc) cutoff_cc=$number ;;
    --resonance-cc) resonance_cc=$number ;;
    --env-mod-cc) env_mod_cc=$number ;;
  esac
  shift 2
done
if ((cutoff_cc == resonance_cc || cutoff_cc == env_mod_cc || resonance_cc == env_mod_cc)); then
  printf 'Control routes must be distinct; choose a different CC for each parameter.\n' >&2
  exit 2
fi
json_value() {
  /usr/bin/plutil -extract "$1" raw -expect "$2" -o - "$report_dir/inventory.json" 2>/dev/null
}
trim_input() {
  # Clipboard text may include a nonbreaking space. Keep internal whitespace
  # intact so the native numeric parser still rejects malformed IDs.
  REPLY=${1//$'\xc2\xa0'/ }
  REPLY="${REPLY#"${REPLY%%[![:space:]]*}"}"
  REPLY="${REPLY%"${REPLY##*[![:space:]]}"}"
}
find_output() {
  output_name=''
  local index id alive channels
  for ((index=0; index<device_count; ++index)); do
    id=$(json_value "audio.devices.$index.id" integer) || continue
    [[ "$id" == "$1" ]] || continue
    alive=$(json_value "audio.devices.$index.alive" bool) || continue
    channels=$(json_value "audio.devices.$index.output.channels" integer) || continue
    if [[ "$alive" == true && "$channels" =~ ^[0-9]+$ ]] && ((channels >= 2)); then
      output_name=$(json_value "audio.devices.$index.name" string) || output_name="Device $id"
      return 0
    fi
  done
  return 1
}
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
device_count=$(json_value audio.devices array) || exit 1
source_count=$(json_value midi.sources array) || exit 1
[[ "$device_count" =~ ^[0-9]+$ && "$source_count" =~ ^[0-9]+$ ]] || exit 1
default_output_id=$(json_value audio.default_output_device_id integer) || default_output_id=''
if [[ -n "$default_output_id" ]] && find_output "$default_output_id"; then
  printf '\nAudio output default: %s [%s]\n' "$output_name" "$default_output_id"
else
  default_output_id=''
  printf '\nNo available stereo default audio output. Enter an ID from the inventory.\n'
fi
while true; do
  printf 'Audio output id (Return accepts default, q cancels): '
  IFS= read -r output_id || exit 0
  trim_input "$output_id"; output_id=$REPLY
  [[ "$output_id" == q || "$output_id" == Q ]] && exit 0
  output_id=${output_id:-$default_output_id}
  [[ -n "$output_id" ]] && break
  printf 'No default is available; enter an audio output id or q.\n'
done
if ! find_output "$output_id"; then
  printf 'Audio output id is not an available stereo device in this inventory.\n' >&2
  exit 2
fi
printf 'Selected audio output: %s [%s]\n' "$output_name" "$output_id"

# Prefer the first online source whose model matches the selected interface.
# With no match, a single available input is an unambiguous alternative.
default_source_id=''; default_source_name=''
only_source_id=''; only_source_name=''; available_sources=0
for ((index=0; index<source_count; ++index)); do
  offline=$(json_value "midi.sources.$index.offline" bool) || continue
  [[ "$offline" == false ]] || continue
  id=$(json_value "midi.sources.$index.unique_id" integer) || continue
  [[ "$id" != 0 ]] || continue
  name=$(json_value "midi.sources.$index.display_name" string) || name="MIDI source $id"
  model=$(json_value "midi.sources.$index.model" string) || model=''
  available_sources=$((available_sources + 1))
  only_source_id=$id; only_source_name=$name
  if [[ -z "$default_source_id" && "$model" == "$output_name" ]]; then
    default_source_id=$id; default_source_name=$name
  fi
done
if [[ -z "$default_source_id" && "$available_sources" == 1 ]]; then
  default_source_id=$only_source_id; default_source_name=$only_source_name
fi
if [[ -n "$default_source_id" ]]; then
  printf 'MIDI input default: %s [%s]\n' "$default_source_name" "$default_source_id"
else
  printf 'No matching or sole MIDI input; enter a source unique_id from the inventory.\n'
fi
while true; do
  printf 'MIDI source unique_id (Return accepts default and starts, q cancels): '
  IFS= read -r source_id || exit 0
  trim_input "$source_id"; source_id=$REPLY
  [[ "$source_id" == q || "$source_id" == Q ]] && exit 0
  source_id=${source_id:-$default_source_id}
  [[ -n "$source_id" ]] && break
  printf 'No default is available; enter a MIDI source unique_id or q.\n'
done
printf '\nChannel 1, monophonic acid. Play/release keys; pitch wheel bends +/-2 semitones.\n'
printf 'CC%s shapes filter envelope, CC%s cutoff, CC%s resonance. Ctrl-C stops.\n' \
  "$env_mod_cc" "$cutoff_cc" "$resonance_cc"
result=0
"$binary" live midi --source-id "$source_id" --output-device-id "$output_id" \
  --seconds 60 --channel 1 --gain-db -18 \
  --cutoff-cc "$cutoff_cc" --resonance-cc "$resonance_cc" --env-mod-cc "$env_mod_cc" \
  2> "$report_dir/live.stderr" | tee -i "$report_dir/live.jsonl" || result=$?
cat "$report_dir/live.stderr" >&2
printf '\nSaved local report: %s\nSession exit: %s\n' "$report_dir" "$result"
exit "$result"

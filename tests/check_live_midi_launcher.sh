#!/usr/bin/env bash
# Exercise the actual helper with a fake executable and generated inventory.
# No CoreAudio/CoreMIDI service or real device is contacted.
set -euo pipefail

test_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
helper=${1:-"$test_dir/../tools/play_midi.sh"}
work_parent=${2:-${TMPDIR:-/tmp}}
mkdir -p "$work_parent"
fixture=$(mktemp -d "$work_parent/mam-live-launcher-XXXXXXXX")
trap 'result=$?; if ((result == 0)); then rm -rf "$fixture"; else printf "Fixture retained: %s\n" "$fixture" >&2; fi' EXIT
mkdir -p "$fixture/tools" "$fixture/build/default"
cp "$helper" "$fixture/tools/play_midi.sh"
export MAM_TEST_CALL_LOG="$fixture/calls"
export MAM_TEST_ARGS="$fixture/args"
export MAM_TEST_INVENTORY_FILE="$fixture/inventory.json"
cat > "$MAM_TEST_INVENTORY_FILE" <<'JSON'
{
  "status": "ok",
  "audio": {
    "default_output_device_id": 42,
    "devices": [
      {"id": 42, "name": "Generated Interface", "alive": true, "output": {"channels": 2}},
      {"id": 43, "name": "Alternative Interface", "alive": true, "output": {"channels": 2}}
    ]
  },
  "midi": {
    "sources": [
      {"unique_id": 1001, "display_name": "Generated MIDI", "model": "Generated Interface", "offline": false},
      {"unique_id": 1002, "display_name": "Alternative MIDI", "model": "Alternative Interface", "offline": false}
    ]
  }
}
JSON
cat > "$fixture/build/default/mam" <<'BASH'
#!/usr/bin/env bash
set -eu
case "$1 ${2-}" in
  '--build-info ')
    printf 'identity\n' >> "$MAM_TEST_CALL_LOG"
    printf '{"generated_fixture":true}\n'
    ;;
  'hardware list')
    printf 'discovery\n' >> "$MAM_TEST_CALL_LOG"
    cat "$MAM_TEST_INVENTORY_FILE"
    ;;
  'live midi')
    printf 'playback\n' >> "$MAM_TEST_CALL_LOG"
    printf '%s\n' "$@" > "$MAM_TEST_ARGS"
    printf '{"event":"generated_playback"}\n'
    ;;
  *) exit 99 ;;
esac
BASH
chmod +x "$fixture/build/default/mam"

cases=0
run_case() {
  case_name=$1; case_input=$2; shift 2
  case_log="$fixture/$case_name.log"
  : > "$MAM_TEST_CALL_LOG"
  rm -f "$MAM_TEST_ARGS"
  printf '%s' "$case_input" > "$fixture/input"
  if bash "$fixture/tools/play_midi.sh" "$@" < "$fixture/input" > "$case_log" 2>&1; then
    case_status=0
  else
    case_status=$?
  fi
  cases=$((cases + 1))
}
fail() {
  printf 'Launcher case %s failed: %s\n' "$case_name" "$1" >&2
  cat "$case_log" >&2
  exit 1
}
expect_status() { [[ "$case_status" == "$1" ]] || fail "exit $case_status, expected $1"; }
expect_contains() { [[ $(cat "$case_log") == *"$1"* ]] || fail "missing output: $1"; }
expect_no_services() { [[ ! -s "$MAM_TEST_CALL_LOG" ]] || fail 'contacted a service'; }
expect_no_playback() { [[ ! -e "$MAM_TEST_ARGS" ]] || fail 'started playback'; }
expect_playback() {
  local cutoff=$1 resonance=$2 envelope=$3 output=${4:-42} source=${5:-1001}
  [[ -f "$MAM_TEST_ARGS" ]] || fail 'did not start playback'
  printf '%s\n' live midi --source-id "$source" --output-device-id "$output" \
    --seconds 60 --channel 1 --gain-db -18 \
    --cutoff-cc "$cutoff" --resonance-cc "$resonance" --env-mod-cc "$envelope" > "$fixture/expected-args"
  diff -u "$fixture/expected-args" "$MAM_TEST_ARGS" || fail 'wrong forwarded arguments'
  expect_contains "CC$envelope shapes filter envelope, CC$cutoff cutoff, CC$resonance resonance."
}

# Help works without a binary, and validation precedes any discovery or playback.
mv "$fixture/build/default/mam" "$fixture/mam-saved"
run_case help '' --help
expect_status 0; expect_no_services; expect_contains 'Defaults: cutoff CC74'
mv "$fixture/mam-saved" "$fixture/build/default/mam"

run_case defaults $'\n\n'
expect_status 0; expect_playback 74 71 1
run_case custom $'\n\n' --cutoff-cc 70 --env-mod-cc 21
expect_status 0; expect_playback 70 71 21
run_case swapped $'\n\n' --cutoff-cc 71 --resonance-cc 74
expect_status 0; expect_playback 71 74 1
run_case boundaries $'\n\n' --cutoff-cc 0 --resonance-cc 119 --env-mod-cc 8
expect_status 0; expect_playback 0 119 8
run_case leading_zeros $'\n\n' --cutoff-cc 00008 --resonance-cc 000119 --env-mod-cc 000000000000000000000000000000000000
expect_status 0; expect_playback 8 119 0
run_case overridden_device $'43\n\n' --cutoff-cc 70
expect_status 0; expect_playback 70 71 1 43 1002
run_case pasted_whitespace $' \xc2\xa0 \n\n'
expect_status 0; expect_playback 74 71 1

for option in --cutoff-cc --resonance-cc --env-mod-cc; do
  for value in '' -1 +1 ' 1' '1 ' 1.5 1e1 1x '1+1' '$((1+1))' 64 120 127 256 999999999999999999999999999; do
    run_case "invalid_$cases" $'\n\n' "$option" "$value"
    expect_status 2; expect_no_services; expect_no_playback
  done
  run_case "missing_$cases" $'\n\n' "$option"
  expect_status 2; expect_no_services
  run_case "duplicate_$cases" $'\n\n' "$option" 2 "$option" 3
  expect_status 2; expect_no_services
done
run_case collision_partial $'\n\n' --cutoff-cc 71
expect_status 2; expect_no_services; expect_contains 'must be distinct'
run_case collision_explicit $'\n\n' --cutoff-cc 2 --env-mod-cc 2
expect_status 2; expect_no_services
run_case unknown $'\n\n' --unknown 1
expect_status 2; expect_no_services
run_case extra_help $'\n\n' --cutoff-cc 70 --help
expect_status 2; expect_no_services

run_case cancel_output $'q\n' --cutoff-cc 70
expect_status 0; expect_no_playback
run_case cancel_source $'\nq\n' --cutoff-cc 70
expect_status 0; expect_no_playback
run_case eof_output '' --cutoff-cc 70
expect_status 0; expect_no_playback
run_case eof_source $'\n' --cutoff-cc 70
expect_status 0; expect_no_playback

printf 'Live MIDI launcher: %s generated cases passed; no hardware services used.\n' "$cases"

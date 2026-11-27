#!/usr/bin/env bash
# Build a fresh console candidate or open one explicit existing app.
set -euo pipefail
repo_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"

usage() {
  printf '%s\n' \
    'Usage: bash tools/console.sh build [--release] [--output-dir NEW_DIRECTORY]' \
    '       bash tools/console.sh open APP_PATH' \
    'Build never opens the app. Open never builds or starts playback.' \
    'Existing output directories are preserved; choose a new directory for each candidate.'
}

if [[ $# == 0 || ${1:-} == --help || ${1:-} == -h ]]; then
  usage
  [[ $# -le 1 ]] || exit 2
  exit 0
fi
action=$1
shift
case "$action" in
  build)
    release=false
    output=''
    while (( $# )); do
      case "$1" in
        --release)
          if [[ "$release" == true ]]; then
            printf 'Duplicate --release option.\n' >&2; exit 2
          fi
          release=true; shift ;;
        --output-dir)
          if [[ -n "$output" || $# -lt 2 || -z "$2" || "$2" == --* ]]; then
            printf 'Supply --output-dir once, followed by a new directory.\n' >&2; exit 2
          fi
          output=$2; shift 2 ;;
        *) printf 'Unknown build option: %s\n' "$1" >&2; usage >&2; exit 2 ;;
      esac
    done
    if [[ -z "$output" ]]; then
      output="$repo_dir/build/console"
      [[ "$release" == false ]] || output="$repo_dir/build/console-release"
    fi
    if [[ -e "$output" || -L "$output" ]]; then
      printf 'Output directory already exists; nothing was replaced: %s\n' "$output" >&2
      printf 'Choose a new candidate with --output-dir NEW_DIRECTORY.\n' >&2
      exit 1
    fi
    mkdir -p -- "$(dirname -- "$output")"
    # mkdir reserves the fresh destination atomically, including competing callers.
    if ! mkdir -- "$output"; then
      printf 'Could not reserve a new output directory: %s\n' "$output" >&2
      exit 1
    fi
    output="$(cd -- "$output" && pwd)"
    build_args=(--output-dir "$output")
    [[ "$release" == false ]] || build_args+=(--release)
    result=0
    bash "$repo_dir/tools/build_console.sh" "${build_args[@]}" || result=$?
    if [[ "$result" -ne 0 ]]; then
      printf 'Build failed; its diagnostics remain in %s. Choose a fresh directory for retry.\n' "$output" >&2
      exit "$result"
    fi
    app="$output/MAM Console.app"
    if [[ ! -x "$app/Contents/MacOS/MAMConsole" ]]; then
      printf 'Build returned without an executable console: %s\n' "$app" >&2
      exit 1
    fi
    printf '\nCandidate ready. Quit an earlier Console, then open this exact app:\n'
    printf '  bash %q open %q\n' "$repo_dir/tools/console.sh" "$app"
    ;;
  open)
    if [[ $# != 1 || -z "$1" ]]; then usage >&2; exit 2; fi
    app=$1
    if [[ ! -x "$app/Contents/MacOS/MAMConsole" ]]; then
      printf 'Console app is missing: %s\n' "$app" >&2
      candidate="$repo_dir/build/console-review-001"
      number=1
      while [[ -e "$candidate" || -L "$candidate" ]]; do
        number=$((number + 1))
        printf -v candidate '%s/build/console-review-%03d' "$repo_dir" "$number"
      done
      printf 'Build a fresh Release candidate, then open that exact result:\n' >&2
      printf '  bash %q build --release --output-dir %q\n' "$repo_dir/tools/console.sh" "$candidate" >&2
      printf '  bash %q open %q\n' "$repo_dir/tools/console.sh" "$candidate/MAM Console.app" >&2
      exit 1
    fi
    # Normalize a relative path before handing it to Launch Services.
    app="$(cd -- "$app" && pwd)"
    printf 'Opening: %s\nQuit any earlier Console first. Audio starts only with Start in the app.\n' "$app"
    open "$app"
    ;;
  *) printf 'Unknown action: %s\n' "$action" >&2; usage >&2; exit 2 ;;
esac

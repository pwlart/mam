#!/usr/bin/env bash
# Resolve named consoles relative to this checkout. Building and opening are explicit.
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
catalog="$root/launch/releases.json"
action=${1:-}
name=${2:-latest}
if [[ $# -gt 2 || ! $action =~ ^(open|path|prepare)$ ]]; then
  echo 'Usage: launch/console.sh {open|path|prepare} [latest|release-name]' >&2
  exit 2
fi
field() { /usr/bin/plutil -extract "$1" raw -o - "$2"; }
if [[ $name == latest ]]; then name="$(field latest "$catalog")"; fi
if [[ ! $name =~ ^[a-z0-9][a-z0-9-]*$ ]] ||
   ! revision="$(field "releases.$name.revision" "$catalog" 2>/dev/null)"; then
  echo "Unknown MAM console selection: $name" >&2
  exit 2
fi
directory="$(field "releases.$name.directory" "$catalog")"
recipe="$(field "releases.$name.recipe" "$catalog")"
if [[ ! $revision =~ ^[0-9a-f]{40}$ || ! $directory =~ ^[a-z0-9][a-z0-9-]*$ || ! $recipe =~ ^(original|release)$ ]]; then
  echo "Invalid release record for $name." >&2
  exit 1
fi
destination="$root/build/$directory"
app="$destination/MAM Console.app"
verify() {
  local bundle=$1 info="$1/Contents/Resources/ConsoleBuildInfo.json"
  if [[ ! -x "$bundle/Contents/MacOS/MAMConsole" || ! -f "$info" ]] ||
     [[ "$(field component "$info")" != console || "$(field git_revision "$info")" != "$revision" ||
        "$(field git_dirty "$info")" != false || "$(field build_type "$info")" != Release ]]; then
    echo "Expected a clean $name console at revision $revision in $bundle" >&2
    return 1
  fi
  /usr/bin/codesign --verify --strict "$bundle"
}
if [[ $action == prepare && ! -e "$destination" && ! -L "$destination" ]]; then
  mkdir -p -- "$root/build"
  staging="$(mktemp -d "$root/build/.prepare-console.XXXXXXXX")"
  trap 'rm -rf -- "$staging"' EXIT
  # A local clone supplies the build's exact Git identity without changing the user's HEAD.
  git -c protocol.allow=never -c protocol.file.allow=always clone --quiet --no-local --no-checkout -- "$root" "$staging/source"
  git -C "$staging/source" -c advice.detachedHead=false checkout --quiet --detach "$revision"
  set -- --output-dir "$staging/output"
  if [[ $recipe == release ]]; then set -- --release "$@"; fi
  bash "$staging/source/tools/build_console.sh" "$@"
  verify "$staging/output/MAM Console.app"
  # Reserve only after verification. A competing prepare or existing build keeps its directory.
  if mkdir -- "$destination" 2>/dev/null; then
    mv -- "$staging/output/MAM Console.app" "$app" || { rmdir -- "$destination"; exit 1; }
  fi
fi
if [[ ! -d "$app" ]]; then
  echo "Missing selected console: $app" >&2
  if [[ -e "$destination" || -L "$destination" ]]; then
    echo "The selected build directory already exists. Inspect it before preparing this release." >&2
  else
    printf 'Prepare it locally: bash %q prepare %q\n' "$root/launch/console.sh" "$name" >&2
  fi
  exit 1
fi
verify "$app"
case "$action" in
  open) exec bash "$root/tools/console.sh" open "$app" ;;
  path|prepare) printf '%s\n' "$app" ;;
esac

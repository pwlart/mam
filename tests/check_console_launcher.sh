#!/usr/bin/env bash
# Generated launcher fixtures only: no compilation, app launch or device services.
set -euo pipefail
source_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
work="$(mktemp -d "${TMPDIR:-/tmp}/mam-console-launcher.XXXXXXXX")"
work="$(cd -- "$work" && pwd)"
trap 'rm -rf -- "$work"' EXIT
repo="$work/checkout with spaces"
mkdir -p "$repo/tools" "$work/bin" "$work/caller"
cp -R "$source_root/launch" "$repo/launch"
cp "$source_root/MAM_LATEST.command" "$repo/"
cp "$source_root/tools/console.sh" "$repo/tools/console.sh"
for name in MAM_CONSOLE MAM_RELEASE MAM_HARDWARE MAM_PLAY; do
  cp "$source_root/$name.command" "$repo/$name.command"
done
export MAM_LAUNCH_TEST_LOG="$work/calls"
export PATH="$work/bin:$PATH"
cat > "$repo/tools/build_console.sh" <<'FIXTURE'
#!/usr/bin/env bash
set -euo pipefail
printf 'build\n' >> "$MAM_LAUNCH_TEST_LOG"
printf '%s\n' "$@" > "$MAM_LAUNCH_TEST_LOG.args"
[[ ${MAM_LAUNCH_TEST_FAIL:-0} == 0 ]] || exit "$MAM_LAUNCH_TEST_FAIL"
output=''
while (( $# )); do
  case "$1" in
    --output-dir) output=$2; shift 2 ;;
    --release) shift ;;
    *) exit 81 ;;
  esac
done
mkdir -p "$output/MAM Console.app/Contents/MacOS"
printf '#!/usr/bin/env bash\nexit 0\n' > "$output/MAM Console.app/Contents/MacOS/MAMConsole"
chmod +x "$output/MAM Console.app/Contents/MacOS/MAMConsole"
FIXTURE
cat > "$work/bin/open" <<'FIXTURE'
#!/usr/bin/env bash
set -euo pipefail
printf 'open\n' >> "$MAM_LAUNCH_TEST_LOG"
printf '%s\n' "$@" > "$MAM_LAUNCH_TEST_LOG.open"
exit "${MAM_LAUNCH_TEST_OPEN_FAIL:-0}"
FIXTURE
cat > "$repo/tools/check_hardware.sh" <<'FIXTURE'
#!/usr/bin/env bash
printf 'hardware\n' >> "$MAM_LAUNCH_TEST_LOG"
exit 23
FIXTURE
cat > "$repo/tools/play_midi.sh" <<'FIXTURE'
#!/usr/bin/env bash
printf 'play\n' >> "$MAM_LAUNCH_TEST_LOG"
printf '%s\n' "$@" > "$MAM_LAUNCH_TEST_LOG.play"
exit 24
FIXTURE
chmod +x "$work/bin/open"
cd "$work/caller"
tool="$repo/tools/console.sh"
fail() { printf 'Launcher fixture failed: %s\n' "$*" >&2; exit 1; }
expect_exit() {
  expected=$1; shift
  result=0
  "$@" > "$work/result" 2>&1 || result=$?
  [[ $result == "$expected" ]] || fail "expected exit $expected, got $result: $*"
}
expect_calls() {
  expected=$1
  actual=0
  [[ ! -f "$MAM_LAUNCH_TEST_LOG" ]] || actual=$(wc -l < "$MAM_LAUNCH_TEST_LOG" | tr -d ' ')
  [[ $actual == "$expected" ]] || fail "expected $expected fake calls, got $actual"
}
expect_exit 0 bash "$tool" --help
expect_exit 2 bash "$tool" unknown
expect_exit 2 bash "$tool" build --open
expect_exit 2 bash "$tool" build --output-dir
expect_exit 2 bash "$tool" build --output-dir ''
expect_exit 2 bash "$tool" build --release --release
expect_exit 2 bash "$tool" build --output-dir a --output-dir b
expect_exit 2 bash "$tool" open
expect_exit 2 bash "$tool" open one two
expect_calls 0

# No implicit build/open or fallback when default bundles do not exist.
expect_exit 1 bash "$repo/MAM_RELEASE.command" < /dev/null
grep -q 'build --release --output-dir' "$work/result" || fail 'missing build guidance'
expect_calls 0

expect_exit 0 bash "$tool" build
expect_calls 1
[[ -x "$repo/build/console/MAM Console.app/Contents/MacOS/MAMConsole" ]] || fail 'default output'
[[ ! -f "$MAM_LAUNCH_TEST_LOG.open" ]] || fail 'build opened app'
if grep -q -- '--release' "$MAM_LAUNCH_TEST_LOG.args"; then fail 'ordinary build gained Release flag'; fi
cp "$repo/build/console/MAM Console.app/Contents/MacOS/MAMConsole" "$work/original"
expect_exit 1 bash "$tool" build
expect_calls 1
cmp "$work/original" "$repo/build/console/MAM Console.app/Contents/MacOS/MAMConsole" || fail 'existing app changed'

expect_exit 0 bash "$tool" build --release
expect_calls 2
grep -q -- '--release' "$MAM_LAUNCH_TEST_LOG.args" || fail 'Release flag missing'
expect_exit 0 bash "$repo/MAM_RELEASE.command" < /dev/null
expect_calls 3
[[ $(cat "$MAM_LAUNCH_TEST_LOG.open") == "$repo/build/console-release/MAM Console.app" ]] || fail 'Release selection'
expect_exit 0 bash "$repo/MAM_CONSOLE.command" < /dev/null
expect_calls 4
[[ $(cat "$MAM_LAUNCH_TEST_LOG.open") == "$repo/build/console/MAM Console.app" ]] || fail 'ordinary selection'

expect_exit 0 bash "$tool" build --release --output-dir 'relative candidate with spaces'
expect_calls 5
candidate="$work/caller/relative candidate with spaces"
[[ -x "$candidate/MAM Console.app/Contents/MacOS/MAMConsole" ]] || fail 'relative output'
expect_exit 0 bash "$repo/MAM_RELEASE.command" "$candidate/MAM Console.app" < /dev/null
expect_calls 6
[[ $(cat "$MAM_LAUNCH_TEST_LOG.open") == "$candidate/MAM Console.app" ]] || fail 'explicit selection'
expect_exit 0 bash "$tool" open 'relative candidate with spaces/MAM Console.app'
expect_calls 7
[[ $(cat "$MAM_LAUNCH_TEST_LOG.open") == "$candidate/MAM Console.app" ]] || fail 'relative open normalization'

# Failure retains diagnostics, does not open anything, and never reuses its output.
expect_exit 19 env MAM_LAUNCH_TEST_FAIL=19 bash "$tool" build --output-dir "$work/failed candidate"
expect_calls 8
[[ -d "$work/failed candidate" ]] || fail 'failed build diagnostics not retained'
expect_exit 1 bash "$tool" build --output-dir "$work/failed candidate"
expect_calls 8
ln -s "$work/nonexistent" "$work/broken output"
expect_exit 1 bash "$tool" build --output-dir "$work/broken output"
expect_calls 8
expect_exit 1 bash "$tool" open "$work/missing/MAM Console.app"
expect_calls 8
expect_exit 17 env MAM_LAUNCH_TEST_OPEN_FAIL=17 bash "$repo/MAM_CONSOLE.command" < /dev/null
expect_calls 9

expect_exit 23 bash "$repo/MAM_HARDWARE.command" < /dev/null
expect_calls 10
expect_exit 24 bash "$repo/MAM_PLAY.command" --cutoff-cc 12 --resonance-cc 13 < /dev/null
expect_calls 11
printf '%s\n' --cutoff-cc 12 --resonance-cc 13 > "$work/expected-play"
cmp "$work/expected-play" "$MAM_LAUNCH_TEST_LOG.play" || fail 'play option forwarding'
expect_exit 2 bash "$repo/MAM_CONSOLE.command" a b < /dev/null
expect_exit 2 bash "$repo/MAM_RELEASE.command" a b < /dev/null
expect_exit 2 bash "$repo/MAM_HARDWARE.command" unexpected < /dev/null
expect_calls 11
printf 'Console launchers: generated spaced-checkout build/open/wrapper fixtures passed.\n'

# A released bundle is chosen by its recorded identity even if other apps exist.
if [[ $(uname -s) == Darwin ]]; then
  selector="$repo/launch/console.sh"
  expect_exit 2 bash "$selector" open '../other'
  expect_exit 1 bash "$repo/MAM_LATEST.command" < /dev/null
  grep -q 'prepare' "$work/result" || fail 'missing pinned prepare guidance'
  registry="$repo/launch/releases.json"
  name=$(/usr/bin/plutil -extract latest raw -o - "$registry")
  dir=$(/usr/bin/plutil -extract "releases.$name.directory" raw -o - "$registry")
  rev=$(/usr/bin/plutil -extract "releases.$name.revision" raw -o - "$registry")
  app="$repo/build/$dir/MAM Console.app"
  mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
  cp /usr/bin/true "$app/Contents/MacOS/MAMConsole"
  cat >"$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>MAMConsole</string>
<key>CFBundleIdentifier</key><string>test.mam.selection</string>
<key>CFBundlePackageType</key><string>APPL</string>
</dict></plist>
PLIST
  write_info() {
    printf '{"component":"console","build_type":"%s","git_dirty":%s,"git_revision":"%s"}\n' "$1" "$2" "$3" >"$app/Contents/Resources/ConsoleBuildInfo.json"
    /usr/bin/codesign --force --sign - "$app" 2>/dev/null
  }
  calls=$(wc -l <"$MAM_LAUNCH_TEST_LOG" | tr -d ' ')
  write_info Release false wrong
  expect_exit 1 bash "$selector" prepare latest
  expect_exit 1 bash "$repo/MAM_LATEST.command" < /dev/null
  write_info Debug false "$rev"
  expect_exit 1 bash "$selector" open "$name"
  write_info Release true "$rev"
  expect_exit 1 bash "$selector" open "$name"
  write_info Release false "$rev"
  expect_exit 0 bash "$selector" prepare latest
  [[ $(bash "$selector" path) == "$app" ]] || fail 'incorrect stable path'
  expect_calls "$calls"
  expect_exit 0 bash "$repo/MAM_LATEST.command" < /dev/null
  [[ $(cat "$MAM_LAUNCH_TEST_LOG.open") == "$app" ]] || fail 'incorrect pinned open'
  expect_exit 31 env MAM_LAUNCH_TEST_OPEN_FAIL=31 bash "$repo/MAM_LATEST.command" < /dev/null
  printf 'tamper\n' >>"$app/Contents/MacOS/MAMConsole"
  if bash "$selector" open latest >"$work/result" 2>&1; then fail 'damaged signature accepted'; fi
  expect_calls "$((calls + 2))"
  echo 'Named console selection and compatibility launchers passed.'
fi

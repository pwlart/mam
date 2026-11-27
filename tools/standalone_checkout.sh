#!/usr/bin/env bash
# Copy committed MAM history to a new independent checkout and prepare its selected console.
set -euo pipefail
if [[ $# != 1 || -z $1 ]]; then echo 'Usage: bash tools/standalone_checkout.sh NEW_DIRECTORY' >&2; exit 2; fi
source_repo="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
if [[ "$(git -C "$source_repo" rev-parse --show-toplevel)" != "$source_repo" ]]; then
  echo 'Run this helper from a MAM Git checkout.' >&2; exit 1
fi
# Acquire an unused destination before Git writes anything. Keep any partial copy for inspection.
mkdir -- "$1" || exit 1
dest="$(cd -- "$1" && pwd)"
git -c protocol.allow=never -c protocol.file.allow=always clone --no-local -- "$source_repo" "$dest"
# Convert the local snapshot's branch tips to local heads before removing its temporary remote.
while read -r branch oid symref; do
  if [[ -z "$symref" ]]; then git -C "$dest" update-ref "refs/heads/$branch" "$oid"; fi
done < <(git -C "$dest" for-each-ref --format='%(refname:strip=3) %(objectname) %(symref)' refs/remotes/origin)
git -C "$dest" remote remove origin
remote="$(git -C "$source_repo" remote get-url origin 2>/dev/null || true)"
case "$remote" in
  https://*|http://*|ssh://*|git://*|*@*:*) git -C "$dest" remote add origin "$remote" ;;
esac
for key in user.name user.email; do
  if value="$(git -C "$source_repo" config --local --get "$key")"; then
    git -C "$dest" config --local "$key" "$value"
  fi
done
bash "$dest/launch/console.sh" prepare latest
printf '\nOpen the working console with %s/MAM_LATEST.command\n' "$dest"

#!/usr/bin/env bash
# Finder entry point for the selected, tested console.
set -u
root="$(cd -- "$(dirname -- "$0")" && pwd)" || exit 1
if [[ $# != 0 ]]; then echo 'Usage: MAM_LATEST.command' >&2; exit 2; fi
result=0
bash "$root/launch/console.sh" open latest || result=$?
if [[ $result != 0 && -t 0 ]]; then
  printf '\nPress Return to close.\n'
  IFS= read -r || true
fi
exit "$result"

#!/usr/bin/env bash
set -eu
root="$(cd -- "$(dirname -- "$0")" && pwd)"
exec bash "$root/launch/MAM_HARDWARE.command" "$@"

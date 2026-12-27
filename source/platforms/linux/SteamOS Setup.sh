#!/bin/sh
# Explicit Steam Deck developer setup. Only the rootless container gets dev packages.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
usage() { printf '%s\n' "Usage: SteamOS Setup.sh --game PATH --tu5 PATH [--container]" >&2; }
game=
tu=
container=no
while test "$#" -gt 0; do
  case "$1" in
    --game|--tu5)
      test "$#" -ge 2 || { usage; exit 2; }
      if test "$1" = --game; then game=$2; else tu=$2; fi
      shift 2 ;;
    --game=*) game=${1#--game=}; shift ;;
    --tu5=*) tu=${1#--tu5=}; shift ;;
    --container) container=yes; shift ;;
    -h|--help) usage; exit 0 ;;
    *) usage; exit 2 ;;
  esac
done
test -n "$game" && test -n "$tu" || { usage; exit 2; }
if test "$container" = no; then
  exec /bin/sh "$root/Start UNO.sh" setup "--game=$game" "--tu5=$tu"
fi
if test "$(id -u)" = 0; then
  echo 'Run this as your normal Steam Deck user, not root.' >&2
  exit 2
fi
command -v podman >/dev/null 2>&1 && command -v distrobox >/dev/null 2>&1 || {
  echo 'Rootless Podman and Distrobox are required for this optional route.' >&2; exit 2;
}
test -e "$game" && test -e "$tu" || { echo 'Select your existing UNO and TU5 paths first.' >&2; exit 2; }
game=$(realpath -- "$game"); tu=$(realpath -- "$tu")
export DBX_CONTAINER_MANAGER=podman
name=uno-steamos-150-build-1c2fd309
image=docker.io/library/debian@sha256:1c2fd3096624441883bc13fd646c376664b3ee8a990fde0f6246e567349512e9
if ! podman container exists "$name"; then
  distrobox create --name "$name" --image "$image" --yes \
    --additional-packages 'ca-certificates clang-19 lld-19 cmake ninja-build build-essential python3'
fi
# Distrobox shares the normal player home. Checking visibility first avoids
# silently exposing an extra host directory if the player used another drive.
distrobox enter --name "$name" -- test -r "$game"
distrobox enter --name "$name" -- test -r "$tu"
exec distrobox enter --name "$name" -- env \
  CC=clang-19 CXX=clang++-19 \
  XDG_DATA_HOME="${XDG_DATA_HOME:-$HOME/.local/share}" \
  XDG_CACHE_HOME="${XDG_CACHE_HOME:-$HOME/.cache}" \
  RECOMPLAUNCHER_DATA="${RECOMPLAUNCHER_DATA:-}" \
  /bin/sh "$root/Start UNO.sh" setup "--game=$game" "--tu5=$tu"

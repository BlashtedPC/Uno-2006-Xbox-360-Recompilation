#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if test -z "${RECOMPLAUNCHER_DATA:-}" && test "${RECOMPLAUNCHER:-}" != 1; then
  case "${1:-play}" in play) test -z "${DISPLAY:-}" || export UNO_REQUIRE_TK=1;; esac
fi
exec "$root/tools/uno-python" "$root/tools/uno_linux.py" "$@"

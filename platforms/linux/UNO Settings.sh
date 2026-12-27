#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if test "$#" -eq 0 && test -n "${DISPLAY:-}"; then export UNO_REQUIRE_TK=1; fi
exec /bin/sh "$root/tools/uno-python" "$root/tools/uno_linux_settings.py" "$@"

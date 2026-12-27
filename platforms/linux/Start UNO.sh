#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
# Tk is needed only for actual GUI setup/repair, not normal play.
# Repair execute permission only on the known packaged wrappers if an
# extractor dropped it. Never follow a replaced symlink.
for tool in clang ld.lld llvm-ar; do
  path="$root/tools/linux-toolchain/$tool"
  if test -f "$path" && test ! -L "$path" && ! test -x "$path"; then
    chmod u+x -- "$path" || {
      echo "UNO could not make its packaged tool executable: $path" >&2
      exit 2
    }
  fi
done
exec /bin/sh "$root/tools/uno-python" "$root/tools/uno_linux.py" "$@"

#!/bin/bash
cd -- "$(dirname -- "$0")" || exit 1
if [[ -d /opt/python/bin && ":$PATH:" != *":/opt/python/bin:"* ]]; then export PATH="/opt/python/bin:$PATH"; fi
if command -v python3 >/dev/null 2>&1; then
 exec python3 -B ./preparar.py "$@"
elif [[ -x ./runtime/ld-linux-aarch64.so.1 && -x ./console-preparer/python/bin/python3.12 ]]; then
 export PYTHONHOME="$PWD/console-preparer/python"
 exec ./runtime/ld-linux-aarch64.so.1 --library-path "$PWD/console-preparer/python/lib:$PWD/runtime/lib" \
  ./console-preparer/python/bin/python3.12 -B -s ./preparar.py "$@"
fi
echo 'Falta Python 3 para ejecutar preparar.py.' >&2
exit 1

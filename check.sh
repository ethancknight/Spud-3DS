#!/usr/bin/env bash
# Reads ../brotato-full and writes output/report.txt.
# Usage: bash check.sh            or: bash check.sh /path/to/project
cd "$(dirname "$0")" || exit 1
for name in python3 python py; do
    # Windows has a fake "python" that only opens the Store, so really run it.
    if "$name" -c 'import sys; sys.exit(sys.version_info < (3, 8))' >/dev/null 2>&1; then
        exec "$name" convert.py "$@"
    fi
done
echo "Python 3 isn't installed in this terminal yet. Install it with:"
echo "    pacman -S --needed python"
echo "then run bash check.sh again."
exit 1

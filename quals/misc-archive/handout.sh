#!/bin/bash
set -e

CWD="$(cd "$(dirname "$0")" && pwd)"
NAME="$(basename "$CWD")"
cd "$CWD"

rm -f "${NAME}_handout.zip"

tmp="$(mktemp -d)"
dir="$tmp/$NAME"
mkdir "$dir"
cp -r compose.yaml Dockerfile entrypoint.sh readflag.c requirements.txt src wsgi.py "$dir"
rm -rf "$dir/src/__pycache__"

cd "$tmp"
zip -r "$CWD/${NAME}_handout.zip" "$NAME"

rm -r "$tmp"
cd "$CWD"

echo "Release files created:"
ls -lh "${NAME}_handout.zip"

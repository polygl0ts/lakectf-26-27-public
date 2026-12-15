#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"

IMAGE=sandwich-deploy
PORT="$(grep -E '^[[:space:]]*port:' challenge.yaml | grep -oE '[0-9]+' | head -1)"
mapfile -t JAIL < <(grep -oE 'JAIL_[A-Z_]+:[[:space:]]*"[^"]*"' challenge.yaml | sed -E 's/:[[:space:]]*"/=/; s/"$//')

ENVARGS=()
for kv in "${JAIL[@]}"; do ENVARGS+=(-e "$kv"); done

docker build -t "$IMAGE" .
echo "listening: nc 127.0.0.1 ${PORT}"
exec docker run --rm -p "${PORT}:5000" \
    --cap-drop all --cap-add chown --cap-add setuid --cap-add setgid --cap-add sys_admin --cap-add mknod \
    --security-opt apparmor=unconfined --security-opt seccomp=unconfined --security-opt systempaths=unconfined \
    "${ENVARGS[@]}" "$IMAGE"

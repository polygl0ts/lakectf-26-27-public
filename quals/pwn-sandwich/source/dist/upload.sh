#!/bin/sh
set -eu
e=$1; h=$2; p=$3
{
	sleep 2; printf '\n\n\n'; echo ': go'; sleep 1
	echo "base64 -d > /tmp/e.gz <<'EOF'"
	gzip -c "$e" | base64
	echo EOF
	echo 'gunzip -c /tmp/e.gz > /tmp/e; chmod +x /tmp/e; echo READY'
	cat
} | socat - "TCP:$h:$p"

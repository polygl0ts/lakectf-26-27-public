#!/bin/sh
set -eu

sed "s|FLAG|${FLAG:?FLAG is not set}|" /readflag.c | gcc -x c -s -o /readflag -

unset FLAG
chmod 0100 /readflag
exec "$@"

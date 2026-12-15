#!/bin/sh
set -eu

# The service posts its score to the shared scorer, so the jail must share the
# container's network namespace instead of getting an isolated one.
printf '\nclone_newnet: false\n' >> "$nsjail_cfg"

# nsjail mounts /srv as the jail's root, so the container's DNS configuration
# has to be present there too.
cp /etc/resolv.conf /srv/etc/resolv.conf

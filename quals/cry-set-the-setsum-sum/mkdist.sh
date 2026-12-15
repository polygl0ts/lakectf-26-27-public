#!/usr/bin/env bash

# Clean the old shit
rm -rf handout.zip
#
# Make sure a Cargo.lock exists
pushd set-the-setsum-sum
cargo build -r
rm -rf target
popd

zip -r handout.zip Dockerfile README.md jail-hook.sh set-the-setsum-sum

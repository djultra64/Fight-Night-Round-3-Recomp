#!/bin/sh
# Work by djultra64.
set -eu
case $0 in */*) dir=${0%/*} ;; *) dir=. ;; esac
exec "$dir/fnr3-launcher" --install "$@"

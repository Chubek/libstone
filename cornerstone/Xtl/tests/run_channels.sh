#!/bin/sh
set -eu
work=$(mktemp -d "${TMPDIR:-/tmp}/xtl-channels.XXXXXX")
cleanup() {
    rm -f "$work/xtl-channels-test.tmp" "$work/xtl-channels-copy.tmp"
    rmdir "$work"
}
trap cleanup EXIT HUP INT TERM
cd "$work"
"$1" "$2"

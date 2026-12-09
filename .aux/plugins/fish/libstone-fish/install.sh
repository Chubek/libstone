#!/bin/sh
# Install Fish autoload files; no changes to config.fish.
set -eu
[ "$#" -eq 0 ] || { printf 'Usage: sh install.sh\n' >&2; exit 2; }
src=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd -P)
dest=${XDG_CONFIG_HOME:-"$HOME/.config"}/fish
for path in functions/stone.fish completions/stone.fish; do
    file="$dest/$path"
    if [ -e "$file" ] || [ -L "$file" ]; then
        if [ -L "$file" ] || [ ! -f "$file" ] || ! cmp -s -- "$src/$path" "$file"; then
            printf 'Won’t overwrite %s\n' "$file" >&2
            exit 1
        fi
    fi
done
mkdir -p -- "$dest/functions" "$dest/completions"
stage=
trap '[ -z "$stage" ] || rm -f -- "$stage"' EXIT
trap 'exit 1' HUP INT TERM
for path in functions/stone.fish completions/stone.fish; do
    file="$dest/$path"
    if [ -f "$file" ] && [ ! -L "$file" ] && cmp -s -- "$src/$path" "$file"; then
        continue
    fi
    stage=$(mktemp "$(dirname -- "$file")/.stone.XXXXXX")
    cat -- "$src/$path" >"$stage"
    ln -T -- "$stage" "$file"
    rm -f -- "$stage"
    stage=
done
printf 'Installed stone for Fish in %s. Open a new Fish shell and run stone help.\n' "$dest"

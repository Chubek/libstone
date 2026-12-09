#!/bin/sh
set -eu
fish_bin=${FISH:-fish}
plugin=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
root="$tmp/lib stone"
mkdir -p "$root"/cornerstone/Cephyr "$root"/firestone/libsynth "$root"/millstone/kernels \
    "$root"/mortarstone/tilly "$root"/headstone/CCAMR "$root"/firestone/libsynth/"old space" \
    "$root"/firestone/libsynth/new "$tmp/incoming" "$tmp/home"
export XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" HOME="$tmp/home"
export STONE_PLUGIN_TEST="$plugin" STONE_TEST_ROOT="$root"
unset LIBSTONE_ROOT
git -C "$root" init -q
git -C "$root" config user.name FishTests
git -C "$root" config user.email fish-tests@example.test
printf '## Tilly\n' >"$root/mortarstone/tilly/README.md"
printf 'needle [literal]\n' >"$root/firestone/libsynth/a b.cpp"
printf 'hello\n' >"$root/headstone/CCAMR/README.md"
printf 'probe:\n\t@printf "build probe\\n"\n' >"$root/mortarstone/tilly/Makefile"
printf 'placeholder' >"$root/cornerstone/Cephyr/README.md"
printf 'placeholder' >"$root/millstone/kernels/demo.h"
touch -d '2022-01-02T03:04:00' "$root/firestone/libsynth/new"
dd if=/dev/zero of="$root/firestone/libsynth/old space/fixture" bs=1024 count=32 2>/dev/null
touch -d '2020-01-02T03:04:00' "$root/firestone/libsynth/old space"
git -C "$root" add .
git -C "$root" commit -qm base

# Test real Fish autoload and completion without sourcing anything into the user shell.
fish_stone() {
    "$fish_bin" --no-config -c 'set -p fish_function_path "$STONE_PLUGIN_TEST/functions";
        set -p fish_complete_path "$STONE_PLUGIN_TEST/completions"; eval $argv' "$@"
}
must_fail() {
    if fish_stone "$1" >"$tmp/out" 2>"$tmp/err"; then
        printf 'unexpected success: %s\n' "$1" >&2
        exit 1
    fi
    grep -F "$2" "$tmp/err" >/dev/null || { cat "$tmp/err" >&2; exit 1; }
}

cd "$root/firestone"
test "$(fish_stone 'stone root')" = "$root"
test "$(fish_stone 'stone cd LiBsYnTh; pwd -P')" = "$root/firestone/libsynth"
test "$(fish_stone 'stone cd; pwd -P')" = "$root"
fish_stone 'stone components' | grep -Fx cornerstone/Cephyr
fish_stone 'stone files libsynth' | grep -F 'a b.cpp'
fish_stone 'stone grep "[literal]" libsynth' | grep -F 'needle [literal]'
test "$(fish_stone 'stone readme Tilly')" = '## Tilly'
test "$(fish_stone 'set -g PAGER cat; stone page "libsynth/a b.cpp"')" = 'needle [literal]'
fish_stone 'set -g VISUAL printf "%s\n"; stone edit "libsynth/a b.cpp"' | grep -Fx "$root/firestone/libsynth/a b.cpp"
fish_stone 'set -g VISUAL printf "%s\n"; stone edit "libsynth/new source.cpp"' | grep -Fx "$root/firestone/libsynth/new source.cpp"
test ! -e "$root/firestone/libsynth/new source.cpp"
fish_stone 'stone make Tilly probe' | grep -Fx 'build probe'
fish_stone 'stone info Tilly' | grep -F '  Makefile'
fish_stone 'stone ls libsynth' | grep -F 'old space'
test "$(fish_stone 'stone dirs libsynth' | head -n 1)" = new
fish_stone 'stone dirs --sort=mtime libsynth' | head -n 1 | grep -F new
fish_stone 'stone dirs --sort size libsynth' | head -n 1 | grep -F 'old space'
fish_stone 'complete -C "stone cd Cep"' | grep -E '^Cephyr[[:space:]]'
fish_stone 'complete -C "stone page tilly/REA"' | grep -E '^tilly/README.md[[:space:]]'
fish_stone 'complete -C "stone patch ch"' | grep -Fx check
fish_stone 'complete -C "stone dirs --sort mt"' | grep -Fx mtime

ln -s "$tmp/incoming" "$root/escape"
must_fail 'stone cd escape' 'outside the libstone checkout'
mkdir -p "$root/firestone/CCAMR"
must_fail 'stone cd CCAMR' 'ambiguous target'
mkdir -p "$tmp/foreign"
git -C "$tmp/foreign" init -q
cd "$tmp/foreign"
must_fail 'stone root' 'not inside libstone'
must_fail 'set -gx LIBSTONE_ROOT "$PWD"; stone root' 'must point to a libstone'
export LIBSTONE_ROOT="$root"
test "$(fish_stone 'stone root')" = "$root"
cd "$tmp/incoming"
printf 'changed\n' >"$root/headstone/CCAMR/README.md"
git -C "$root" diff >'diff with spaces.patch'
git -C "$root" restore -- headstone/CCAMR/README.md
base=$(git -C "$root" rev-parse HEAD)
fish_stone 'stone patch stat "diff with spaces.patch"' | grep -F README.md
fish_stone 'stone patch check "diff with spaces.patch"'
test "$(cat "$root/headstone/CCAMR/README.md")" = hello
fish_stone 'stone patch apply "diff with spaces.patch"'
test "$(cat "$root/headstone/CCAMR/README.md")" = changed
must_fail 'stone patch apply "diff with spaces.patch"' 'patch does not apply'
fish_stone 'stone status CCAMR/README.md' 2>/dev/null && exit 1
fish_stone 'stone diff headstone/CCAMR' | grep -F '+changed'
git -C "$root" commit -qam 'fixture patch'
git -C "$root" format-patch -1 --stdout >mail.patch
git -C "$root" reset -q --hard "$base"
printf 'dirty\n' >"$root/headstone/CCAMR/README.md"
must_fail 'stone patch am mail.patch' 'clean tracked working tree'
git -C "$root" restore -- headstone/CCAMR/README.md
fish_stone 'stone patch am mail.patch'
test "$(git -C "$root" log -1 --format=%s)" = 'fixture patch'
test "$(cat "$root/headstone/CCAMR/README.md")" = changed

# Override cannot silently make patch/status operate on another checkout.
export GIT_DIR="$tmp/foreign/.git" GIT_WORK_TREE="$tmp/foreign"
test "$(fish_stone 'stone root')" = "$root"
fish_stone 'stone info headstone/CCAMR' | grep -F 'fixture patch'
printf 'Fish smoke test passed\n'

# Check plugin installation and a fresh Fish autoload, including conflicts.
unset GIT_DIR GIT_WORK_TREE
mkdir -p "$XDG_CONFIG_HOME/fish/completions"
ln -s "$tmp/foreign/.git/config" "$XDG_CONFIG_HOME/fish/completions/stone.fish"
if sh "$plugin/install.sh" >"$tmp/out" 2>"$tmp/err"; then
    echo 'installer overwrote a symlink' >&2; exit 1
fi
test ! -e "$XDG_CONFIG_HOME/fish/functions/stone.fish"
rm "$XDG_CONFIG_HOME/fish/completions/stone.fish"
sh "$plugin/install.sh"
sh "$plugin/install.sh"
# --no-config skips Fish's usual initialization, including user autoload paths.
export STONE_PLUGIN_TEST="$XDG_CONFIG_HOME/fish"
test "$(fish_stone 'stone root')" = "$root"
fish_stone 'complete -C "stone page tilly/REA"' | grep -E '^tilly/README.md[[:space:]]'
test ! -e "$XDG_CONFIG_HOME/fish/config.fish"

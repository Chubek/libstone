# Shared setup for tests that compare interpreted and generated programs.
tmp=$(mktemp -d "${TMPDIR:-/tmp}/synthmx-parity.XXXXXX")
trap 'rm -rf "$tmp"' 0

synthmx=$PWD/synthmx
emit_and_compile() {
    "$synthmx" check "$1"
    "$synthmx" emit "$1" > "$tmp/program.cpp"
    ${CXX:-c++} -std=c++20 -Wall -Wextra -Wpedantic -Werror -Iinclude \
        "$tmp/program.cpp" -o "$tmp/program"
}

reject() {
    diagnostic=$1
    cat > "$tmp/bad.smx"
    if "$synthmx" check "$tmp/bad.smx" > "$tmp/stdout" 2> "$tmp/stderr"; then
        printf 'expected check to fail for:\n' >&2
        cat "$tmp/bad.smx" >&2
        exit 1
    fi
    if ! grep -Fq "$diagnostic" "$tmp/stderr"; then
        cat "$tmp/stderr" >&2
        exit 1
    fi
}

parity() (
    spec=$1
    expected_status=$2
    shift 2
    cd "$tmp/run"
    interpreted=0
    native=0
    "$synthmx" run "$spec" "$@" < "$tmp/input" \
        > "$tmp/interpreted.out" 2> "$tmp/interpreted.err" || interpreted=$?
    "$tmp/program" "$@" < "$tmp/input" \
        > "$tmp/native.out" 2> "$tmp/native.err" || native=$?
    if [ "$native" -ne "$expected_status" ] || [ "$interpreted" -ne "$native" ]; then
        printf 'expected exit %s, got interpreted %s and native %s\n' \
            "$expected_status" "$interpreted" "$native" >&2
        cat "$tmp/interpreted.err" "$tmp/native.err" >&2
        exit 1
    fi
    for channel in out err; do
        cmp "$tmp/expected.$channel" "$tmp/interpreted.$channel"
        cmp "$tmp/interpreted.$channel" "$tmp/native.$channel"
    done
)

#!/bin/sh
set -eu
runner=$1
test "$("$runner" -p -e '2+3*4')" = 14
test "$(printf 'puts "hello"\n' | "$runner" -)" = hello
"$runner" -d -e 'def f(x); x + 1; end; f(3)' | grep 'CALL' >/dev/null
if "$runner" -e '1/0' >/dev/null 2>&1; then exit 1; fi
if "$runner" -e 'if true' >/dev/null 2>&1; then exit 1; fi
test "$("$runner" examples/counter.rb)" = 15

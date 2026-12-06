#!/bin/sh
set -eu

work=$(mktemp -d build/qsynth/check.XXXXXX)
trap 'rm -f "$work"/*; rmdir "$work"' EXIT

runner=build/qsynth/s7-run
"$runner" qsynth/checks.scm

qsynth() {
    "$runner" qsynth/cli.scm "$@"
}

example=qsynth/examples
qsynth generate "$example/pricing.lang" > "$work/compiler.scm"
qsynth run "$work/compiler.scm" "$example/pricing.qs" "$example/static.scm" \
    "$example/inputs.scm" > "$work/vm.out"
test "$(cat "$work/vm.out")" = 173
qsynth generate "$example/fade.lang" > "$work/fade-compiler.scm"
qsynth run "$work/fade-compiler.scm" "$example/fade.qs" - \
    "$example/fade.inputs.scm" > "$work/fade.out"
test "$(cat "$work/fade.out")" = 127
# Rewrite source before normal compilation; compare behavior on a dynamic input.
printf '%s\n' '(program (x) (add x 0))' > "$work/rewrite.qs"
printf '%s\n' '(= (add ?x 0) ?x)' > "$work/rewrite.rules"
qsynth rewrite "$work/rewrite.qs" "$work/rewrite.rules" > "$work/rewritten.qs"
test "$(cat "$work/rewritten.qs")" = '(program (x) x)'
printf '%s\n' '(123)' > "$work/rewrite.inputs"
qsynth run "$work/fade-compiler.scm" "$work/rewrite.qs" - "$work/rewrite.inputs" > "$work/original.out"
qsynth run "$work/fade-compiler.scm" "$work/rewritten.qs" - "$work/rewrite.inputs" > "$work/rewritten.out"
cmp "$work/original.out" "$work/rewritten.out"
qsynth bytecode "$work/compiler.scm" "$example/pricing.qs" "$example/static.scm" \
    > "$work/bytecode.scm"
grep -q '(halt)' "$work/bytecode.scm"

qsynth c "$work/compiler.scm" "$example/pricing.qs" "$example/static.scm" > "$work/pricing.c"
cat > "$work/driver.c" <<'EOF'
#include <stdio.h>
unsigned long qs_run(unsigned long count);
int main(void)
{
    printf("%lu\n", qs_run(12));
    return qs_run(9) != 68 || qs_run(10) != 145 || qs_run(65535) != 65527;
}
EOF
${CC:-cc} -std=c99 -pedantic -Wall -Wextra -Werror \
    "$work/pricing.c" "$work/driver.c" -o "$work/pricing"
"$work/pricing" > "$work/c.out"
cmp "$work/vm.out" "$work/c.out"

printf '%s\n' '((unit 7) (count 12))' > "$work/all-static.scm"
qsynth c "$work/compiler.scm" "$example/pricing.qs" "$work/all-static.scm" \
    > "$work/static.c"
grep -q 'qs_run(void)' "$work/static.c"
grep -q 'return 173UL;' "$work/static.c"

# A surface name need not survive a write/read round trip as quoted data.
printf '%s\n' '(language (primitive a\z +))' > "$work/escaped.lang"
printf '%s\n' '(program () (a\z 7 11))' > "$work/escaped.qs"
qsynth generate "$work/escaped.lang" > "$work/escaped-compiler.scm"
test "$(qsynth residual "$work/escaped-compiler.scm" "$work/escaped.qs")" = '(() 0 (lit 18))'

printf '%s\n' '(language) (language)' > "$work/extra.lang"
if qsynth generate "$work/extra.lang" > "$work/rejected.out" 2> "$work/error.out"; then
    echo "qsynth accepted trailing input" >&2
    exit 1
fi
test ! -s "$work/rejected.out"
grep -q 'expected exactly one datum' "$work/error.out"

# The standard library is discoverable data, not a hard-coded list.
test "$(find qsynth/stdlib -name '*.lang' | wc -l)" -ge 15
qsynth targets > "$work/targets"
grep -q '^amd64$' "$work/targets"

# Exercise the shared template used by the assembly backend. The VM is the
# reference for the amd64 executable.
cat > "$work/ops.lang" <<'EOF'
(language (use base bits))
EOF
cat > "$work/ops.qs" <<'EOF'
(program (a b)
  (if (lt a b)
      (let ((shifted (shl a 3))
            (folded (shr b 2)))
        (add (bit-xor shifted folded)
             (add (bit-or (bit-and a b) 17)
                  (sub (rem a (add b 1)) (div a (add b 1))))))
      (add (bit-xor (shl b 1) (shr a 1)) (mask 12))))
EOF
printf '%s\n' '(12345 6789)' > "$work/ops.inputs.scm"
qsynth generate "$work/ops.lang" > "$work/ops-compiler.scm"
qsynth run "$work/ops-compiler.scm" "$work/ops.qs" - "$work/ops.inputs.scm" \
    > "$work/ops.vm"
cat > "$work/ops-driver.c" <<'EOF'
#include <stdio.h>
unsigned long qs_run(unsigned long a, unsigned long b);
int main(void)
{
    printf("%lu\n", qs_run(12345, 6789));
    return 0;
}
EOF
qsynth c "$work/ops-compiler.scm" "$work/ops.qs" > "$work/ops.c"
${CC:-cc} -std=c99 -pedantic -Wall -Wextra -Werror \
    "$work/ops.c" "$work/ops-driver.c" -o "$work/ops-c"
"$work/ops-c" > "$work/ops.cout"
cmp "$work/ops.vm" "$work/ops.cout"
qsynth asm amd64 "$work/ops-compiler.scm" "$work/ops.qs" > "$work/ops.s"
${CC:-cc} -std=c99 "$work/ops.s" "$work/ops-driver.c" -o "$work/ops-asm"
"$work/ops-asm" > "$work/ops.asm"
cmp "$work/ops.vm" "$work/ops.asm"

# Cross-assemble the other catalog targets when llvm-mc is available. These
# checks establish syntax and register/offset validity, not execution.
if command -v llvm-mc >/dev/null 2>&1; then
    qsynth asm arm64 "$work/ops-compiler.scm" "$work/ops.qs" > "$work/ops-arm64.s"
    llvm-mc -triple=aarch64 -filetype=obj "$work/ops-arm64.s" \
        -o "$work/ops-arm64.o"
    qsynth asm rv64 "$work/ops-compiler.scm" "$work/ops.qs" > "$work/ops-rv64.s"
    llvm-mc -triple=riscv64 -mattr=+m -filetype=obj "$work/ops-rv64.s" \
        -o "$work/ops-rv64.o"
fi

# A library may depend on another library without duplicating its rules.
printf '%s\n' '(language (use encoding))' > "$work/library.lang"
printf '%s\n' '(program () (bcd-decode8 66))' > "$work/library.qs"
qsynth generate "$work/library.lang" > "$work/library-compiler.scm"
qsynth residual "$work/library-compiler.scm" "$work/library.qs" \
    > "$work/library.residual"
grep -q '(lit 42)' "$work/library.residual"

echo "qsynth checks passed"

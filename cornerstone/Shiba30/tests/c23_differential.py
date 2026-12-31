"""C23 preprocessing, syntax, and constraint regressions against a host C compiler.

The compiler is an oracle only for the selected, portable test inputs, not for
overall conformance. Unsupported valid C23 syntax is skipped per case.
"""
import json
import re
import subprocess
import sys

SHIBA, CC, GROUP = sys.argv[1:]

# C23 6.10.5.1-4: prescan, rescanning, placemarkers and __VA_OPT__.
PREPROCESS = {
    "prescan-stringize": """
#define VALUE 23
#define RAW(x) #x
#define EXPAND(x) RAW(x)
RAW(VALUE) EXPAND(VALUE)
""",
    "rescan-across-boundary": """
#define APPLY(x) x
#define FUNC(x) [x]
#define ALIAS FUNC
APPLY(ALIAS)(ok)
""",
    "empty-placemarkers": """
#define CAT(a,b) a ## b
CAT(,x) CAT(x,) CAT(,) CAT(he,llo)
""",
    "va-opt-expanded-empty": """
#define EMPTY
#define F(...) begin __VA_OPT__(present) end
F() F(EMPTY) F(token)
""",
    "va-opt-paste": """
#define H2(X,Y,...) __VA_OPT__(X ## Y,) __VA_ARGS__
H2(a,b,c,d) H2(a,b)
""",
    "va-opt-stringize-placemarker": """
#define H3(X,...) #__VA_OPT__(X ## X X ## X)
H3(,0)
""",
    "va-opt-paste-placemarker": """
#define H4(X,...) __VA_OPT__(a X ## X) ## b
H4(,1)
""",
    "conditional-short-circuit": """
#if (1 || (1 / 0)) && (0 ? (1 / 0) : 1)
selected
#else
wrong
#endif
""",
    "elifdef": """
#define PRESENT 1
#if 0
wrong
#elifdef PRESENT
selected
#elifndef ABSENT
wrong
#endif
""",
}

# C23 6.2.1 / 6.7: typedef scope and declarator parsing, plus C23 syntax.
# These are syntax tests; they deliberately avoid semantic diagnostics.
VALID = {
    "typedef-inner-shadow": "typedef int T; void f(void) { int T; T = 1; } T x;\n",
    "typedef-parameter-scope": "typedef int T; int f(int T) { return T; } T x;\n",
    "nested-declarators": "typedef int T; T (*f(T (*p)(T)))(T);\n",
    "generic-selection": "int f(int x) { return _Generic(x, int: 1, default: 0); }\n",
    "designated-initializer": "struct S { int a[2]; }; struct S s = { .a = {[1] = 4} };\n",
    "c23-empty-initializer": "int a[3] = {};\n",
    "c23-bitint": "unsigned _BitInt(9) x = 0b1'0000uwb;\n",
    "c23-attributes": "[[nodiscard]] int f(void);\n",
}
INVALID = {
    "missing-expression": "int f(void) { return 1 + ; }\n",
    "unclosed-declarator": "int (*f(int x)(void);\n",
    "missing-initializer": "int x = ;\n",
    "bad-generic": "int x = _Generic(, int: 1);\n",
}
CONSTRAINTS = {
    "array-size-typed": (True, "typedef int A[3]; static_assert(sizeof(A)==3*sizeof(int));"),
    "array-size-false": (False, "static_assert(sizeof(int[3])==2*sizeof(int));"),
    "nested-array-size": (True, "int a[2][3]; static_assert(sizeof(a)==6*sizeof(int));"),
    "computed-array-size": (True, "enum {N=3}; int a[N+2]; static_assert(sizeof(a)==5*sizeof(int));"),
    "string-size": (True, 'char s[]="abc"; static_assert(sizeof(s)==4);'),
    "inferred-scalar-array": (True, "int a[]={1,[3]=4,5}; static_assert(sizeof(a)==5*sizeof(int));"),
    "empty-unknown-array": (False, "int a[] = {};"),
    "short-character-array": (False, 'char a[2] = "abc";'),
    "record-size": (True, "struct S{int a[3];}; static_assert(sizeof(struct S)==3*sizeof(int));"),
    "record-size-false": (False, "struct S{int a,b;}; static_assert(sizeof(struct S)==sizeof(int));"),
    "recursive-record-by-value": (False, "struct S{struct S itself;};"),
    "incomplete-record-array": (False, "struct S; struct S objects[2];"),
    "fixed-enum-overflow": (False, "enum E : unsigned char {A=256};"),
    "fixed-enum-implicit-overflow": (False, "enum E : unsigned char {A=255, B};"),
    "record-variable-member": (False, "void f(int n){struct Bad {int a[n];};}"),
    "unsigned-constant-wrap": (True, "static_assert((unsigned int)-1 > 0);"),
    "valid-loop-control": (True, "void f(int n) { while (n--) { if (n) continue; break; } }"),
    "valid-forward-goto": (True, "void f(void) { goto done; done: return; }"),
    "goto-out-of-vla-scope": (True, "void f(int n) { { int a[n]; goto done; } done: ; }"),
    "valid-static-assert": (True, 'static_assert(1, "true");'),
    "short-circuit-assertion": (True, "static_assert(1 || 1 / 0);"),
    "unevaluated-call-assertion": (True, "int f(void); static_assert(sizeof(f()) == sizeof(int));"),
    "automatic-initializer-call": (True, "int f(void); void g(void) { int x = f(); }"),
    "static-initializer-sizeof-call": (True, "int f(void); int x = sizeof(f());"),
    "parameter-qualifier": (True, "int f(int *restrict p); int f(int *p) {return *p;}"),
    "extern-inherits-visible-static": (True, "static int x; void f(void) { extern int x; }"),
    "valid-modifiable-lvalues": (
        True, "void f(int *p, int i) { *(p + i) += 1; ++i[p]; }",
    ),
    "inference-converts-initializer": (
        True, "int call(int); void f(void) { const int n = 1; int a[2]; "
              "auto copy = n; auto p = a; auto fn = call; copy = fn(p[0]); }",
    ),
    "inference-uses-arithmetic-conversions": (True, "auto n = 1 + 2u; extern unsigned n;"),
    "inference-uses-floating-suffix": (True, "auto n = 1.0f + 2; extern float n;"),
    "inference-parenthesized-declarator": (True, "auto (n) = 1; extern int n;"),
    "inference-initializer-has-nested-scope": (
        True, "void f(void) { auto n = sizeof(int (*)(int n, int a[sizeof(n)])); }",
    ),
    "valid-recursive-record": (
        True, "struct S { struct S *next; int x; }; int f(struct S *p) { return p->next->x; }",
    ),
    "valid-shadowed-tag": (
        True, "struct S { int x; }; int f(void) { struct S { int y; }; "
              "struct S s = {1}; return s.y; }",
    ),
    "valid-thread-local": (
        True, "static _Thread_local int x; void f(void) { extern _Thread_local int x; "
              "static _Thread_local int y; y = x; }",
    ),
    "valid-character-array-braces": (True, 'char a[4] = {"abc"};'),
    "valid-brace-elision": (True, "int a[2][2] = {1,2,3,4};"),
    "valid-record-brace-elision": (True, "struct S {int a[2]; int b;}; struct S s = {1,2,3};"),
    "valid-nested-designator": (True, "struct S {int a[2];}; struct S s = {.a[1] = 4};"),
    "valid-function-name": (True, "int f(void) { return sizeof(__func__); }"),
    "valid-generic-result": (True, "int f(void) { int x; return _Generic(x, int: 1, default: 2); }"),
    "undeclared-identifier": (False, "int f(void) { return undeclared; }"),
    "excess-array-elements": (False, "int f(void) { int a[2] = {1,2,3}; return 0; }"),
    "sizeof-void": (False, "int f(void) { return sizeof(void); }"),
    "sizeof-incomplete-record": (False, "int f(void) { return sizeof(struct Missing); }"),
    "sizeof-function": (False, "int f(void); int g(void) { return sizeof(f); }"),
    "nonexistent-designated-member": (False, "struct S {int a;}; struct S s = {.bogus = 1};"),
    "out-of-range-designator": (False, "int a[2] = {[3] = 4};"),
    "negative-designator": (False, "int a[2] = {[-1] = 4};"),
    "generic-without-match": (False, "int f(void) { return _Generic(1, double:2); }"),
    "generic-result-type": (False, "int f(void) { return _Generic(1, int: (int*)0, default: 2); }"),
    "mixed-type-specifiers": (False, "unsigned float x;"),
    "incompatible-redeclaration": (False, "char x; int x;"),
    "call-arity": (False, "int f(int); int g(void) { return f(); }"),
    "missing-return-value": (False, "int f(void) { return; }"),
    "duplicate-generic-default": (False, "int x = _Generic(0, default: 1, default: 2);"),
    "failed-static-assert": (False, 'static_assert(0, "false");'),
    "evaluated-call-assertion": (False, "int f(void); static_assert(f());"),
    "file-initializer-call": (False, "int f(void); int x = f();"),
    "static-initializer-call": (False, "int f(void); void g(void) { static int x[1] = {f()}; }"),
    "inference-without-initializer": (False, "void f(void) { auto n; }"),
    "inference-with-braced-initializer": (False, "void f(void) { auto n = {1}; }"),
    "inference-self-reference": (
        False, "void f(void) { int n = 1; { auto n = n; } }",
    ),
    "constexpr-self-reference": (False, "constexpr int n = n;"),
    "inferred-integer-suffix-mismatch": (False, "auto n = 1UL; extern long n;"),
    "inferred-floating-suffix-mismatch": (False, "auto n = 1.0f; extern double n;"),
    "inferred-pointer-mismatch": (
        False, "void f(void) { int a[2]; auto p = a; char *q = p; }",
    ),
    "inferred-function-arity": (
        False, "int call(int); void f(void) { auto fn = call; fn(); }",
    ),
    "inferred-type-in-generic-association": (
        False, "auto n = 1; int x = _Generic(n, int: 1, typeof(n): 2);",
    ),
    "inferred-const-qualification": (
        False, "void f(void) { const auto n = 1; n = 2; }",
    ),
    "duplicate-record-member": (False, "struct S { int x; int x; };"),
    "duplicate-enumerator": (False, "enum E { A=1, A=2 };"),
    "enumerator-conflicts-across-enums": (False, "enum E { A }; enum F { A };"),
    "incompatible-tag-redefinition": (False, "struct S { int a; }; struct S { int b; };"),
    "incompatible-record-member-type": (False, "struct S { int a; }; struct S { char a; };"),
    "conflicting-enum-redefinition": (False, "enum E { A=0 }; enum E { A=1 };"),
    "compatible-tag-redefinition": (True, "struct S { int a; }; struct S { int a; };"),
    "compatible-enum-redefinition": (True, "enum E { A=0,B=1 }; enum E { B=1,A=0 };"),
    "nested-tag-shadowing": (True, "struct S { int a; }; void f(void){struct S{int b;};}"),
    "weakened-alignment": (False, "_Alignas(1) int x;"),
    "maximum-alignment-specifier": (True, "_Alignas(1) _Alignas(16) int x;"),
    "pointer-int-comparison": (False, "int f(int *p){return p==42;}"),
    "pointer-forbidden-arithmetic-comparison": (False, "int f(int *p){return p==1+1;}"),
    "pointer-null-constant-comparison": (True, "int f(int *p){return p==1-1;}"),
    "pointer-nullptr-comparison": (True, "int f(int *p){return p==nullptr;}"),
    "static-vla": (False, "void f(int n){static int a[n];}"),
    "static-vla-through-typedef": (False, "void f(int n){typedef int A[n]; static A a;}"),
    "static-pointer-to-vla": (True, "void f(int n){static int (*p)[n];}"),
    "static-array-of-pointers-to-vla": (True, "void f(int n){static int (*p[3])[n];}"),
    "floating-bitfield": (False, "struct S{float x:3;};"),
    "duplicate-promoted-member": (False, "struct S{struct {int x;};int x;};"),
    "duplicate-promoted-member-reverse": (False, "struct S{int x;struct {int x;};};"),
    "reordered-unnamed-bitfield-redefinition": (False, "struct S{int a:3; int:3;}; struct S{int:3; int a:3;};"),
    "conflicting-bitfield-width-redefinition": (False, "struct S{int a:3;}; struct S{int a:4;};"),
    "mixed-fixed-enum": (False, "enum E : unsigned int; enum E { A };"),
    "valid-promoted-member": (True, "struct S{struct {int x;};int y;};"),

    "invalid-alignment": (False, "alignas(3) int value;"),
    "assignment-to-rvalue": (False, "void f(void) { (1 + 2) = 4; }"),
    "update-through-pointer-to-const": (False, "void f(const int *p) { (*p)++; }"),
    "assignment-to-array": (False, "void f(void) { int a[2], b[2]; a = b; }"),
    "address-of-rvalue": (False, "void f(void) { (void)&(1 + 2); }"),
    "noninteger-modulo": (False, "int f(float x) { return x % 2; }"),
    "logical-operator-on-aggregate": (
        False, "struct S { int member; }; int f(struct S x) { return x && 1; }",
    ),
    "noninteger-subscript": (False, "int f(int *p) { return p[1.0]; }"),
    "missing-member": (False, "struct S { int x; }; int f(struct S *p) { return p->missing; }"),
    "update-const-member": (False, "struct S { int x; }; void f(const struct S *p) { p->x++; }"),
    "address-of-bit-field": (
        False, "struct S { unsigned x:1; }; void f(struct S s) { (void)&s.x; }",
    ),
    "block-thread-local-without-static-or-extern": (False, "void f(void) { _Thread_local int x; }"),
    "thread-local-function": (False, "_Thread_local int f(void);"),
    "thread-local-mismatch-across-scopes": (
        False, "void f(void) { extern _Thread_local int x; } void g(void) { extern int x; }",
    ),
    "stray-break": (False, "void f(void) { break; }"),
    "stray-continue": (False, "void f(void) { switch (0) { default: continue; } }"),
    "undefined-label": (False, "void f(void) { goto missing; }"),
    "goto-into-vla-scope": (False, "void f(int n) { goto done; int a[n]; done: ; }"),
    "duplicate-label": (False, "void f(void) { a: ; a: ; }"),
    "duplicate-default": (False, "void f(void) { switch (0) { default: ; default: ; } }"),
    "duplicate-converted-case": (
        False, "void f(unsigned x) { switch (x) { case -1: break; case ~0u: break; } }",
    ),
}

# The host checks acceptance here; only Shiba's end-of-function warning is specified.
SWITCH_FLOW = {
    "converted-constant-case": (
        False, "int f(void) { switch (~0u) { case -1: return 1; default: break; } }",
    ),
    "constant-case-break": (
        True, "int f(void) { switch (1) { case 1: break; default: return 1; } }",
    ),
    "switch-without-labels": (True, "int f(int x) { switch (x) { return 1; } }"),
    "case-inside-loop": (
        False, "int f(void) { switch (1) { while (0) { case 1: break; } return 1; } }",
    ),
    "goto-out-of-case": (
        True, "int f(void) { switch (1) { case 1: goto end; default: return 1; } end: ; }",
    ),
}

TOKEN = re.compile(
    r"""(?:u8|u|U|L)?"(?:\\.|[^"\\])*"|"""
    r"""(?:u8|u|U|L)?'(?:\\.|[^'\\])*'|"""
    r"""[A-Za-z_]\w*|(?:\d|\.\d)(?:[\w.]|[eEpP][+-])*|"""
    r"""%:%:|>>=|<<=|\.\.\.|##|->|\+\+|--|<<|>>|<=|>=|==|!=|&&|\|\||"""
    r"""[*\/%+\-&^|!<>=]=|<:|:>|<%|%>|%:|[^\s]"""
)


def run(argv, source):
    return subprocess.run(argv, input=source, text=True, capture_output=True, timeout=15)


def tokens(text):
    return TOKEN.findall(text)


def main():
    failures = []
    skipped = []
    cc_base = [CC, "-std=c2x", "-x", "c"]
    baseline = run(cc_base + ["-fsyntax-only", "-"], "int baseline;\n")
    if baseline.returncode:
        print(f"Host compiler cannot run C2x tests: {baseline.stderr}", file=sys.stderr)
        return True
    if GROUP == "preprocess":
        for name, source in PREPROCESS.items():
            ref = run(cc_base + ["-E", "-P", "-"], source)
            if ref.returncode:
                skipped.append(name)
                continue
            actual = run([SHIBA, "--no-config", "-E"], source)
            if actual.returncode or tokens(actual.stdout) != tokens(ref.stdout):
                failures.append(f"{name}: host={ref.stdout!r}; shiba={actual.stdout!r}; "
                                f"status={actual.returncode}; stderr={actual.stderr!r}")
    elif GROUP == "frontend":
        for name, source in VALID.items():
            ref = run(cc_base + ["-fsyntax-only", "-"], source)
            if ref.returncode:
                skipped.append(name)
                continue
            actual = run([SHIBA, "--no-config"], source)
            try:
                doc = json.loads(actual.stdout) if not actual.returncode else None
                assert isinstance(doc["nodes"], list) and doc["nodes"]
            except (ValueError, KeyError, TypeError, AssertionError):
                failures.append(f"{name}: expected AST; status={actual.returncode}; "
                                f"stderr={actual.stderr!r}; stdout={actual.stdout[:200]!r}")
        for name, source in INVALID.items():
            ref = run(cc_base + ["-fsyntax-only", "-"], source)
            if not ref.returncode:
                failures.append(f"{name}: host unexpectedly accepted invalid syntax")
                continue
            actual = run([SHIBA, "--no-config"], source)
            if not actual.returncode:
                failures.append(f"{name}: expected syntax rejection; stdout={actual.stdout[:200]!r}")
    elif GROUP == "semantic":
        shiba_analyze = [SHIBA, "--no-config", "--analyze", "--sink", "memory"]
        cc_semantic = cc_base + ["-pedantic-errors", "-fsyntax-only", "-"]
        for name, (valid, source) in CONSTRAINTS.items():
            ref = run(cc_semantic, source)
            if bool(ref.returncode) == valid:
                if valid:
                    skipped.append(name)
                    continue
                failures.append(f"{name}: host unexpectedly accepted invalid source")
                continue
            actual = run(shiba_analyze, source)
            if bool(actual.returncode) == valid or (not valid and ": error:" not in actual.stderr):
                failures.append(f"{name}: shiba status={actual.returncode}; "
                                f"stderr={actual.stderr!r}")
        for name, (warns, source) in SWITCH_FLOW.items():
            ref = run(cc_semantic, source)
            if ref.returncode:
                failures.append(f"{name}: host rejected valid source: {ref.stderr!r}")
                continue
            actual = run(shiba_analyze, source)
            warning = "<stdin>:1: warning: control may reach end of non-void function 'f'\n"
            expected = warning if warns else ""
            if actual.returncode or actual.stderr != expected:
                failures.append(f"{name}: expected stderr={expected!r}; "
                                f"shiba status={actual.returncode}; stderr={actual.stderr!r}")
    else:
        raise ValueError(GROUP)
    if skipped:
        print("Host compiler lacks support for:", ", ".join(skipped))
    for failure in failures:
        print("FAIL:", failure, file=sys.stderr)
    print(f"{GROUP}: {len(failures)} failures, {len(skipped)} host skips")
    return bool(failures)


if __name__ == "__main__":
    sys.exit(main())

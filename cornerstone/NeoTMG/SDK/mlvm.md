# MLVM backend and dialect SDK

NeoTMG builds its optional backend against the actual `novostone/MLVM`
registry, Tria-generated flat parser, interpreter arithmetic, and MLVM's
MuLL scalar/native pipeline. It does not duplicate MLVM's generic parser
or reinterpret arbitrary MLVM dialects as integer arithmetic.

    make mlvm
    printf '2+3*4\n' | bin/neotmg translate examples/postfix.t \
      --plugin examples/extensions/Tools.pl --pass postfix-ir \
      --pass mlvm --pass mlvm-run
    # 14

`mlvm` converts parameterless straight-line `ssa` artifacts into MLVM
text and verifies them. For text/bytes, it parses them directly.
Values named `%0` in the old JSON SSA become `%v0` in MLVM's grammar.

## Dialects are context-owned

The actual MLVM registry starts with `neoint` (NeoTMG's wrapping i64
calculator), `arith` (MLVM finite binary64 and bool), and `func` (scalar
return). Register a new namespace with a JSON descriptor:

    bin/neotmg pipe examples/dialects/calc.mlvm \
      --dialect examples/dialects/calc.json --pass mlvm-verify \
      --pass mlvm-lower --pass mlvm-run
    # 42

Or have a TMG grammar generate custom dialect operations directly:

    printf 6x7 | bin/neotmg translate examples/dialects/calc.t --full \
      --dialect examples/dialects/calc.json --pass mlvm --pass mlvm-run

The descriptor contains a namespace and a list of operations, each with
exact operand/result type names, region/successor counts (default zero),
and nonempty explicit effects. `lower_to` optionally aliases an operation
to another operation with the same signature, regions, successors, and
effect set. Aliases are checked against the real MLVM registry, must not
cycle, and are applied operation by operation; the transformed module is
parsed and verified again. Authors are responsible for semantic
equivalence beyond signature/effect equality.

A dialect without a lowering can be *verified* but not necessarily run.
For custom procedural lowering, register a Perl callback:

    $sdk->register_dialect($schema);
    $sdk->register(dialect_lowering => optimize => sub {
        my ($a)=@_;  # a verified MLVM artifact
        return {kind=>'mlvm',data=>my_transform($a->{data})};
    });
    my $after=$sdk->pipeline($artifact,['mlvm-lower-with:optimize']);

The callback's output is parsed and verified independently. The same
extension point is available via
`--dialect-lowering NAME=LANG:FILE` for trusted Lua, CCAMR, Xtl and MuLL
scripts returning MLVM text. Dialect schemas themselves may be produced
by scripts returning JSON:

    printf 6x7 | bin/neotmg translate examples/dialects/calc.t --full \
      --dialect-script ccamr:examples/dialects/calc.lua --pass mlvm --pass mlvm-run

Use `bin/neotmg list --dialect FILE` to see available namespaces, or
`bin/neotmg pipe /dev/null --dialect FILE --pass mlvm-schema` to inspect
operation descriptors from the real registry. Schemas are per SDK
instance and must be supplied again when verifying a saved custom module
in another process.

## Backend stages

| Pass | Output |
|---|---|
| mlvm | verified flat MLVM module, or integer SSA conversion |
| mlvm-verify | verified canonical text and inferred exact types |
| mlvm-schema | registered dialect/operation metadata |
| mlvm-lower | verified alias-lowered module |
| mlvm-lower-with:NAME | verified procedural lowering |
| mlvm-run | scalar result via MLVM integer arithmetic or MLVM-to-MuLL execution |
| mlvm-ssa-export | verified `neoint` module to JSON integer SSA |
| mlvm-mull | MLVM's scalar-to-MuLL source |
| mlvm-graph | MLVM's MuLL graph |
| mlvm-mu3ac | MLVM's Mu3AC instructions |
| mlvm-assembly | Linux AMD64 assembly from MLVM's MuLL backend |

For integer SSA, `neoint.constant` takes one exact i64 literal;
`add`, `sub`, `mul` wrap to 64 bits, `sdiv` and `srem` trap on
zero or minimum divided by -1, `eq` and `lt` yield i64 0/1. All
operations execute eagerly, including unused divisions. MLVM provides
checked arithmetic; the NeoTMG adapter explicitly implements wrapping
on the add/sub/mul overflow edge. The final operation must return i64.

For an integer native object:

    printf '2+3*4\n' | bin/neotmg translate examples/postfix.t \
      --plugin examples/extensions/Tools.pl --pass postfix-ir --pass mlvm \
      --pass mlvm-ssa-export --pass native -o expression.o

For an MLVM floating-point or Boolean module, use the actual MLVM
`arith`/ `func` scalar dialects and `mlvm-assembly`. The output is a
Mu3AC program requiring Firestone's matching runtime, not the calculator's
`neotmg_entry` ABI:

    bin/neotmg pipe examples/dialects/calc.mlvm --dialect examples/dialects/calc.json \
      --pass mlvm-assembly -o calc.s
    c++ -std=c++20 -pthread -I../../firestone/libdsl calc.s \
      ../../firestone/libdsl/mull/mu3ac/Runtime.cpp \
      ../../firestone/libdsl/mull/mu3ac/Main.cpp -o calc
    ./calc

The MLVM flat textual syntax intentionally excludes CFG blocks, region
bodies, successor edges and named attributes. NeoTMG's separately
implemented native SSA CFG backend supports blocks and arguments;
converting arbitrary CFG, memory, or calls to flat MLVM is rejected, not
silently flattened. MLVM's f64 and bool backend cannot execute wrapping
i64 with exact integer semantics. Generic dialect registration does not
magically implement arbitrary effectful operations. Custom transformations,
plugins and target rules are trusted code. No sandbox is implied.

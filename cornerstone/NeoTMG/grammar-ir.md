# Linked grammars and TMG-IR/1

NeoTMG now compiles a historical TMG grammar in three stages:

1. Parse declarations and the grammar tree, attaching original byte offsets
   and line/column locations to labels and actions. Directive lines remain
   represented by whitespace during classic parsing so source positions
   do not shift.
2. Link rule calls, start labels, branches, static state-table destinations,
   parameter and built-in arities, translation names and certain statically
   known delivery indices. Reject definitely invalid references and direct
   or mutual unconditional leading-call recursion. Expose conservative
   nullability, reachability, overlapping-choice commitment and possible
   zero-progress recursion diagnostics. Dynamic rules and plugin callbacks
   are not assumed pure or consuming.
3. Lower each parsing rule into a flat, verified control-flow block with
   explicit success/failure edges and a return terminator. All ordinary
   nested parsing arguments are recursively lowered into the same IR.
   Deferred translation and arithmetic operations retain structured,
   separately checked payloads. The default engine executes the IR;
   the independent historic tree-control interpreter remains available for
   differential tests and compatibility.

## Embedding

```perl
use lib 'lib';
use NeoTMG;
my $sdk = NeoTMG->new;
my $module = $sdk->compile('%start main'."\n".
    'main: <x> = { <accepted> * };');
my $report = $module->analysis;
my $ir = $module->ir;
$module->verify_ir($ir);
my $result = $module->run('x',full=>1,render=>1);
my $reference = $module->run('x',full=>1,render=>1,engine=>'reference');
print $result->{data};
```

The analysis report has `entry`, `diagnostics` (severity, code, message,
rule, offset, location), `nullable`, `reachable`, possible call/transfer
edges, and known external and dynamic parameter names. Diagnostics with
severity error abort compilation. To opt in to warnings-as-errors pass
`strict_grammar=>1` to `compile`. Legacy rules that share names with
built-ins or registered actions keep their historic precedence, with
shadowing diagnostics. Declared tokens that collide with built-ins,
rules or other tokens are errors.

TMG's classic `bin/tmg --compile` exporter still embeds both the compiled
IR and reference interpreter in its standalone Perl script. The compiler
requires only standard Perl/core modules, including Scalar::Util and
Storable. Alternate SDK parsers own their own analysis and cannot expose
the TMG-specific IR. `analysis` and `ir` return defensive copies.

## Representation

A module has format `TMG-IR/1`, entry label, named rule blocks, tagged
translation templates, initialized data, and the linked external/dynamic
name sets. A block contains an entry PC, optional PROC declaration (which
does not participate in first-action commitment), and instructions.
An action instruction carries its typed action, span, optional alias, and
two edges:

- `["pc", N]`: forward transfer inside the block;
- `["return", 0|1]`: finish the current parse frame;
- `["jump", "name"]`: branch through the current dynamic environment
  (the target may be a parameter-bound parsing group).

A return instruction has an explicit Boolean result. The VM also honors
dynamic goto/gotab transfers produced by action primitives; a taken
conditional branch has priority just as in classic TMG. A failed
action rolls back its cursor; a failed invocation restores its entry
cursor. Scanner state, explicitly emitted text, variables and plugin
state retain historical effects.

The verifier rejects malformed action and expression variants, unknown
call/jump targets, malformed declaration and template instructions, and
out-of-range/backward local PC edges. Source linking excludes static
errors before lowering. `verify_ir` is a compiler invariant checker, not
an admission mechanism for hostile third-party IR; there is deliberately
no public untrusted IR loader. Dynamic callback results, rule argument
bindings, labels and translation references remain checked at runtime.

## Execution limits

Both engines support the following optional Perl run parameters
(decimal nonnegative integers):

| Setting | Default | Scope |
| --- | ---: | --- |
| `steps` | 1,000,000 | Action and render dispatches |
| `max_input` | 64 MiB | Input length |
| `max_output` | 64 MiB | Combined stdout/diagnostic data and intermediate rendering |
| `max_word` | 16 MiB | Current scanner word |
| `max_scan` | 128 MiB | Literal attempts, consumed scanner bytes and callback advances, including retries |
| `max_deliveries` | 1,000,000 | Cumulative delivered bundles/text/templates |

Compilation also rejects grammar source over 8 MiB. The existing parsing
and translation recursion bounds remain. Raw CLI input is byte-oriented;
Perl SDK strings use Perl string length units. Regex evaluation and
callback-internal work remain outside the scanner step/byte budgets;
never use the in-process trusted engine as an untrusted grammar sandbox.

The analysis is conservative: predicate values, higher-order calls,
callbacks and dynamic control transfers can make exact nullability,
reachability or termination undecidable. Only unambiguous leading-call
recursion is rejected outright; potential recursion is reported as a
warning and remains subject to runtime bounds. Call/branch reachability
is a static approximation; alternate entry selection and higher-order
calls may make other rules accessible. Numeric translation indices are
statically checked only where the number of earlier deliveries is known.

See `t/grammar_ir.t` for executable linker, verifier, budget, action and
reference/IR differential tests, including malformed grammars, nested
parameter closures, commitment, dynamic goto, and historical examples.

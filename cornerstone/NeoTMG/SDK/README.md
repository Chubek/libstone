# NeoTMG Perl SDK

Run SDK/embed.pl from any directory. The smallest embedded compiler uses
the lib folder on Perl's module path.

    use lib 'lib';
    use NeoTMG;
    my $sdk = NeoTMG->new;
    my $parser = $sdk->compile('main: <x> = { <accepted> * };');
    my $a = $parser->run('x', full => 1, render => 1);
    $sdk->pipeline($a, [], 'stdout');

Compile once and run repeatedly. Compilation captures the current action
registry. Each run starts with fresh TMG state. Errors throw Perl exceptions.
The instance initially includes core passes and sinks. The CLI automatically
loads IDLGen. Embedders opt into it explicitly.

    $sdk->load('plugins/IDLGen/IDLGen.pl');
    my $src = NeoTMG::read_file('examples/math.neo');
    my $out = $sdk->call(generator => 'idlgen', $src, {target=>'webidl'});
    $sdk->pipeline($out, ['idl-ir', 'idlgen:proto3'], 'file:math.proto');

## Plugin ABI

A plugin is a trusted Perl file returning a registration callback. Its two
arguments are the SDK instance and the plugin's absolute directory. Use a
distinct Perl package. Register callbacks once per instance. Duplicate
names within one category are rejected. The loader caches registration
code by absolute path. Use a weak reference if a registered callback
retains the SDK instance.

    package Example::Wrap;
    use strict;
    use warnings;
    sub {
        my ($sdk, $dir) = @_;
        $sdk->register(pass => wrap => sub {
            my ($a, $tag) = @_;
            die "missing tag\n" unless defined $tag;
            return {%$a, data=>"<$tag>$a->{data}</$tag>"};
        });
    };

Save the example as Wrap.pl and use "bin/neotmg pipe --plugin Wrap.pl
--pass wrap:result". The first colon separates stage and argument.
An artifact is a hash reference with kind and data, plus optional model,
diagnostic or other metadata. Each pass returns an artifact. If a
transformation changes the meaning of the model, update or drop the model
field. The idl-ir pass reads the actual payload from data.

| Registration | Input | Callback result |
| --- | --- | --- |
| action | Context, then literal and variable values | Action reply or undef for failure |
| frontend | Source bytes | Model hash |
| validator | Model hash | Throw on rejection |
| generator | Validated model | Artifact with optional marker or plain flag |
| pass | Artifact, optional string argument | New artifact |
| sink | Artifact, optional string argument | Perform final operation or throw |
| parser | Grammar bytes, input bytes, run options hash | Artifact with optional diagnostic |
| selector | Artifact, optional string argument | Artifact; use kind `assembly` for the assembler |

IDLGen reserves generator name idlgen for its driver. It takes source and
options including target, frontend, plain and checks (validator callbacks).
Use --check NAME to add a validator to the CLI. The standard validator
runs first. All SDK generators receive structured data including the
optional code arrays. Set marker to the target line-comment prefix, or
plain to 1 if appending a payload would be invalid.

Actions receive input, pos, word and a mutable per-run state hash.
Return {consume=>N, word=>STRING, text=>STRING}. Every field is optional.
consume advances by N bytes, word replaces the scanner string and text
delivers one delayed translation. Return undef to fail without consuming.
State changes are retained on backtracking. Builtins have precedence.
See examples/extensions/Tools.pl for a complete plugin and LineIDL.pl
for a frontend. Use "bin/neotmg list --plugin PATH" to inspect the registry.

An alternate parser owns the entire parse, including any `full`, `start`,
`trace`, `render` or `steps` semantics it supports. Use
`$sdk->compile($grammar, parser => $name)->run($input, %options)` or
`$sdk->translate($grammar, $input, parser => $name, %options)`. Compiling
captures the registered callback; each invocation receives its own options.

The `select` pipeline pass invokes a selector, defaulting to `x86-64`.
`select:NAME:ARGUMENT` passes the optional argument on to the selector.
`native` selects and assembles; `assemble` takes assembly directly. The
result of assembling is a binary `object` artifact.

## C plugin ABI

Build the Perl XS loader with `make native`, then call
`$sdk->load_native($shared_library)` or use `--native-plugin FILE`. This
feature needs the headers for the Perl used at runtime and a C toolchain
with `dlopen`. The core Perl SDK does not require the XS loader.
See [`neotmg_plugin.h`](neotmg_plugin.h) for the versioned entry point,
callback and allocator contracts. The allocator controls the C bridge
buffers for that plugin; Perl continues to own the TMG interpreter state.
[`native.c`](../examples/extensions/native.c) implements all four callback
roles and a bounded allocator.

## Scripting protocol

Use --backend NAME=LANG:FILE for IDL generation, --action NAME=LANG:FILE
for a TMG action, or --pass LANG:FILE for a postprocessor. --before LANG:FILE
preprocesses grammar or IDL input. Each script invocation has fresh state.
Callbacks requiring persistent state can use a Perl plugin.

Lua and CCAMR receive local variables data, kind and model. Return a
string from the script body. The backend sees JSON bytes in data plus
a native table in model. Arrays are one-based and scalar values are
strings. For actions, data is the scanner word and model contains word,
args and remaining. Return the exact string fail to reject an action.
Otherwise the returned bytes become a translation. Use an SDK action to
consume input directly. See examples/extensions/api.lua and upper.lua.

Xtl scripts receive data and kind as Tcl variables. For IDL generators
they also receive module and the methods and records name lists. Write
the result on stdout, using puts -nonewline for exact byte termination.
See examples/extensions/index.txl and banner.txl.

MuLL scripts receive `data` and `kind` as byte strings and `model` as a
MuLL value. Models use records and zero-based lists; strings remain byte
strings and booleans, numbers and nil retain their types. Return a string
from the script. For an action, return `fail` to reject the match; otherwise
the result is translation text. For `--parser-script NAME=mull:FILE`,
`data` is input and `model` contains `grammar` and `options`. For
`--selector-script NAME=mull:FILE`, `data` and `kind` describe the input
artifact and `model` contains `artifact` (the original model, if present)
and `argument` (the optional selector argument).

External commands run once per stage. A nonzero process exit aborts the
pipeline. stdout becomes the next stage's data. stderr is inherited.
For a repeated or performance-sensitive operation use a native Perl
callback. Plugins and scripts run as the invoking user.

## Version 2 additions

- [Linked grammar analysis and TMG-IR/1](../grammar-ir.md)
- [Versioned artifacts and pass contracts](artifacts.md)
- [All eight native roles and structured actions](Extensions-v2.md)
- [Native CFG backend](native-backend.md)
- [MLVM multi-dialect registry and backend](mlvm.md)
- [Firestone grammar diagnostics and repair suggestions](../grammar-diagnostics.md)

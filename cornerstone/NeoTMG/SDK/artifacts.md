# Versioned artifacts and pass contracts

Existing Perl plugins retain the hash envelope `{kind => ..., data =>
...}` with optional JSON-compatible `model`. Every pipeline validates
initial and returned envelopes (including pipelines with zero stages).
Registered kind validators run on both. Changing bytes or kind with the
same model invalidates the stale model unless a declared contract
explicitly allows preservation. Built-in byte/script transforms drop
the prior model. Passes may provide a newly constructed model.

For a checked, versioned pipeline:

    $sdk->register_artifact_kind('custom', sub {
        my ($a)=@_; die "invalid custom payload" unless ...;
    });
    $sdk->register(pass => convert => sub { ... });
    $sdk->register_pass_contract('convert',
        input=>['custom'], output=>['ssa'], model=>'invalidate');
    my $a=$sdk->typed_artifact({kind=>'custom',data=>$payload});
    my $out=$sdk->pipeline($a,['convert','mlvm','mlvm-run']);

The strict envelope has schema `NeoTMG/artifact/1` and a provenance
array covering source and each pass with input/output kinds, SHA-256
byte digests, operation name and argument. Strict pipelines require
registered kinds and declared stage contracts; `--typed` activates
checking at the CLI. The sink still receives the payload, not the
metadata envelope. Legacy pipelines accept existing custom kinds and
undeclared passes while enforcing declared contracts when present.

A contract uses input/output arrays of kind names (or `*` for generic
adapters). Model policies are:

- `invalidate` (default): drop an unchanged model when payload changes.
- `preserve`: adapter declares representational transformation that can
  keep the semantic model; its author must establish correctness.
- `replace`: require a new model when changing an artifact.

Typed schemas are validators, not complete semantics proofs. For example
the SSA code generator and MLVM parser perform independent semantic
verification when compiling their inputs.

SDK plugin registration is transactional at the dictionary level; a
failed Perl plugin initialization rolls back added registrations. The
plugin's arbitrary external effects cannot be undone. Native ABI v2
supports explicit initialization/finalization; see Extensions-v2.md.
Process transport is bounded by environment variables documented there.
Source reads and artifact payloads also have configurable positive limits
`NEOTMG_MAX_INPUT_BYTES` and `NEOTMG_MAX_ARTIFACT_BYTES` (default 64 MiB).

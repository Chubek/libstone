# Directive action sequences

Existing single-action declarations remain unchanged. A layout directive can
also run an ordered, bounded sequence of primitive or registered SDK actions:

```
directive pair layout 2 2 sequence [["emit_data",[1,"$1"]],["emit_data",[2,"$2"]]];
```

Each entry is `[action_name, parameter_list]`; parameter lists use the same
scalar values, positional `$1` references, and `$args` splice as single-action
declarations. Argument counts and all substitutions are checked before any
action runs. Actions run in order at the same source location with the normal
layout checks. Sequences contain at most 32 actions, each with at most 128
parameters and at most 4096 arguments after substitution. They are restricted
to layout directives and cannot contain
`structured_instruction`, whose input uses special unsplit parsing. Actions
cannot themselves be nested sequences; SDK callbacks remain trusted.

The sequence form is distinguished by its nested JSON entries, so existing
SDK actions named `sequence` with scalar parameters remain compatible.
Failures during action execution abort assembly but do not roll back side
effects of trusted SDK callbacks.

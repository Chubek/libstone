---
name: ccamr-postscript-operators
description: Creates lqps-backed Lua modules for the PostScript engine under headstone/CCAMR. Use when implementing or updating operators from .info/postscript-guide/commands or adding a custom PostScript operator as a new module.
disable-model-invocation: true
---

# Author CCAMR PostScript operators

Create `.lua` operator modules for the requested commands, not a translator for
whole PostScript programs. Paths below are relative to the repository root.

## 1. Specify the operator

1. Read `headstone/CCAMR/AGENTS.md` and find any existing PostScript modules,
   loader contract, and `lqps` API or design notes before choosing an interface.
2. Look up the exact, case-sensitive name in
   `.info/postscript-guide/commands/index.html`. Follow the link to the command
   reference (`references/<slug>/index.html`) or category page. A page may cover
   several names (e.g. `references/brackets/index.html` covers `[` and `]`). If
   the guide is missing or unclear, obtain the relevant PostScript Language
   Reference entry or ask for it; don't infer semantics from the name.
3. Record the source, language level (if relevant), and each operand form as
   `before -> after` in bottom-to-top order. Include accepted types, state changes,
   named PostScript errors and the state left on failure. For a custom operator,
   use the supplied specification, mark it as an extension, and clarify missing
   behavior before implementing it. Don't silently replace a standard name.

## 2. Write the module

1. Follow the established engine layout and module contract. If there is no
   layout yet, use one module per operator at
   `headstone/CCAMR/postscript/operators/<stem>.lua`. Keep the exact PostScript
   name in the export, not inferred from the filename. Use safe, distinct stems
   for punctuation (e.g. `array-open.lua` exports `[`; `if.lua` exports `if`).
2. Use `lqps` for access to engine-owned state and shared PostScript semantics:
   stacks, typed values, errors, procedure scheduling, graphics and resources.
   If the interface is not yet defined, use the
   [draft contract and `exch` example](draft-contract.md). Label such modules as
   drafts and list missing `lqps` calls in the handoff; don't implement or ship a
   stand-in runtime or assume an undocumented API is already available.
3. Check stack depth, types, access and ranges before committing changes where
   the operator requires it. Match error precedence and failure state. Don't
   inherit Lua coercions or indexing by accident: for example, PostScript `idiv`
   truncates toward zero, unlike Lua `//`.
4. Keep modules free of load-time side effects and shared mutable state. The
   engine registers trusted modules by exported operator name; neither standard
   operators nor extensions should require a new CCAMR opcode or a dispatcher
   case. Never turn a name from a PostScript program into a Lua load path. Keep
   file, device and output effects behind `lqps` capabilities, and use only Lua
   features supported by CCAMR. The guide is a development reference, not a
   runtime dependency.

## 3. Verify and hand off

- Run `luac5.4 -p` on each Lua file if available. If the CCAMR CLI is available,
  use `ccamr_cli --emit sexpr --file <file>` for a CCAMR parser check.
- Test each operand form, including stack order, unaffected operands, observable
  state changes and applicable named errors. Before `lqps` exists, use a small
  test double for the documented calls; keep it out of the operator directory.
- When the engine exists, use its test harness to exercise dispatch through the
  real `lqps` and verify a new extension loads by its exact name without changes
  to the dispatcher. Parse checks and test doubles don't prove integration.
- Report the operator names and output paths, the references used, what passed,
  and what still depends on the engine or `lqps`.

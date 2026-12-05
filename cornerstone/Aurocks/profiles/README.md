# Aurocks m4 profile contract

Invoke GNU `m4 -P profile.m4 grammar.m4`. A profile installs the quote
delimiter and defines `AUROCK_EMIT`, which the document calls after
defining the data. Use prefixed m4 builtins such as `m4_define` and
`m4_dnl`. For example:

```m4
m4_changequote(`@@',`@@')m4_dnl
m4_define(@@AUROCK_CALLBACK_PROFILE@@)m4_dnl
m4_define(@@AUROCK_EMIT@@,@@productions=AUROCK_RULE_COUNT
@@)m4_dnl
```

`AUROCK_FORMAT_VERSION` is `1`. The numeric table macros are comma-separated
decimal integers. An empty table is written as `0` for profiles with no
zero-length array representation; use its logical count. A document
without callback tables defines `AUROCK_TABLE_ERROR` instead; it reports
the reason and exits when `AUROCK_CALLBACK_PROFILE` is defined.

| Macros (prefix `AUROCK_`) | Contents |
| --- | --- |
| `TERM_COUNT`, `NT_COUNT`, `STATE_COUNT`, `RULE_COUNT` | Table dimensions. The rule count includes augmented rule zero. |
| `START_NT`, `ACCEPT_STATE`, `MAX_RHS` | Start nonterminal, accepting state, and maximum RHS length (at least one). |
| `NAME_LEN`, `NAME_BYTES` | Start production name as bytes. |
| `NT_NAME_OFF`, `NT_NAME_BYTES` | Nonterminal names in first-definition order. |
| `TERM_NAME_OFF`, `TERM_NAME_BYTES`, `PATTERN_OFF`, `PATTERN_BYTES` | Terminal labels and patterns in first-use order. Adjacent offsets delimit an entry in the corresponding byte list. |
| `TERM_IGNORE` | `1` for the optional `%skip` terminal, always last if present; `0` otherwise. |
| `DFA_START`, `DFA_ACCEPT`, `DFA_NSTATES`, `DFA_NEDGES` | Initial state for each terminal, accepting flag for each DFA state, state and edge counts. |
| `DFA_EDGE_OFF`, `DFA_EDGE_COUNT`, `DFA_EDGE_BYTE`, `DFA_EDGE_NEXT` | Per-state ranges of outgoing edges, with input byte and target state for each edge. |
| `RULE_LHS`, `RULE_LEN` | LHS nonterminal and number of RHS symbols for each rule. |
| `ACTION_OFF`, `ACTION_COUNT`, `ACTION_DATA`, `ACTION_DATA_COUNT` | State-major matrix with `TERM_COUNT + 1` columns (EOF last). Offsets and counts index `(kind, argument)` pairs; kinds are `1` for shift, `2` for reduce, `3` for accept. Shift arguments are state IDs; reduce arguments are rule IDs. `ACTION_DATA_COUNT` counts individual integers. |
| `GOTO`, `GOTO_COUNT` | State-major matrix of goto states with one column per nonterminal; `-1` means absent. |

The native C profile uses `m4_undivert(731)` to copy opaque C source
without rescanning it as m4. That diversion is reserved and automatically
discarded after profile expansion if unused.

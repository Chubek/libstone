# Semantic scripting SDK

Register an analysis script with `sh_lua_stage(context, SH_ANALYZE, script)`.
When the selected semantic model has run, the local `lshiba30` table permits
inspecting its published frontend facts and accumulated diagnostics. The
script may emit an additional warning or error:

```lua
if lshiba30.semantic_status() == 1 then  -- SH_SEMANTIC_CHECKED
    for id = 0, lshiba30.count() - 1 do
        local ty = lshiba30.semantic_type(id)
        if ty and ty.pointers > 2 then
            lshiba30.semantic_emit(id, "project.deep_pointer",
                                   "Review this pointer indirection", true)
        end
    end
end
```

The example is a project-specific lint rule, not a C language constraint.
The last argument is a Boolean: true produces a warning; false produces an
error that rejects compilation. Only registered SH_ANALYZE Lua stage scripts
may emit semantic diagnostics; ordinary directive/format/sink scripts are
read-only. An error is a compiler diagnostic, not merely a Lua exception.

| Lua query | Xtl query | Result |
| --- | --- | --- |
| `semantic_status()` | `shiba_semantic_status` | Numeric `sh_semantic_state` |
| `semantic_revision()` | `shiba_semantic_revision` | Semantic fact revision |
| `semantic_type(id)` | `shiba_semantic_type id` | Record with spelling, pointers, is_unsigned, read_only, has_extent, optional extent |
| `semantic_declaration(id)` | `shiba_semantic_declaration id` | Declaration AST ID |
| `semantic_visible(id)` | `shiba_semantic_visible id` | Visible names, list |
| `diag_count()` | `shiba_diag_count` | Diagnostic count |
| `diag(index)` | `shiba_diag index` | Diagnostic record |

The Lua queries belong to `lshiba30`. Both bindings use zero-based AST IDs
and diagnostic indices. Missing facts return nil in Lua and an empty result in
Xtl; visible names are returned as lists. Record values in Xtl are
dictionary-compatible lists, for example:

Xtl rejects negative or non-integer indices; a nonnegative index outside the
available range returns an empty result. Lua returns nil for invalid scalar
lookups and an empty list for `semantic_visible` when no names are available.

```tcl
if {[shiba_diag_count] > 0} {
    set d [shiba_diag 0]
    puts [dict get $d message]
}
```

The diagnostic fields match `sh_diag_record`: code, message, severity, has_span,
file, begin, end, line, byte_column, logical_file and logical_line. Physical
span offsets and logical preprocessing locations are distinct. Missing strings
are nil in Lua and empty in Xtl. Records copy all returned values into the
interpreter, rather than borrowing compiler storage. Lua sizes exceeding its
signed integer range are decimal strings.

The Xtl adapter is a directive/format/sink bridge rather than an analysis-pass
registry; these commands never mutate the compiler. Consult the current
semantic status before interpreting facts. NOT_RUN, INCOMPLETE, INVALID or
STALE are not equivalent to a checked result, and scripts must not infer facts
that the current provider has not published.

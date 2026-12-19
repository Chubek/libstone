# Lua IR formats

Register a formatter with `--lua format NAME FILE`, then select it with
`--format NAME`. These examples run from the repository root with `shiba` on
`PATH`:

```sh
formats=cornerstone/Shiba30/formats
printf 'int x = 1;\n' |
  shiba --lua format dot "$formats/dot.lua" --target graph --format dot > ir.dot
printf 'int x = 1;\n' |
  shiba --lua format listing "$formats/listing.lua" --target linear --format listing
```

| Script | Output |
| --- | --- |
| `dot.lua` | Graphviz DOT. Every instruction is a node named `i<ID>`, with its opcode and optional text in the label and its AST origin in the `origin` attribute. `graph` includes the directed, relation-labeled edges; `linear` emits only nodes. |
| `listing.lua` | A tab-separated, one-row-per-instruction listing with `id`, `origin`, `op`, and `text` columns. Both IR targets produce the same listing. |

Both use zero-based IDs and preserve instruction order. DOT also preserves edge
order, parallel edges, and self-loops. An instruction with no AST origin has
origin `-`. Tabs, newlines, carriage returns and other ASCII control bytes in
fields are shown as `\t`, `\n`, `\r` and `\xHH`. Literal backslashes are doubled
to distinguish them from these escapes. In the listing, tabs delimit fields
and quotes are literal characters. DOT adds the quoting needed by Graphviz;
a line break between the opcode and text is part of the node layout. Non-IR
targets fall back to their JSON document followed by a newline.

## What to check

For the example above, DOT starts with `digraph ir {`, includes `i0` and at
least one `->` edge, and ends with `}`. Changing its target to `linear` leaves
the nodes the same and removes the edges. The listing starts with the four
column names and has one row for each instruction, starting at ID `0`. Compare
the IDs, origins and text to `--target linear --format json`.

With an adapter that emits quotes, literal `\n`, actual newlines and tabs in
instruction text or edge relations, each DOT statement and listing record still
occupies one physical line. The literal two-character sequence `\n` appears as
`\\n` in the listing and in the rendered graph label. An actual newline in the
data appears as `\n` in both. An adapter that clears the IR and emits nothing
produces an empty digraph and a header-only listing.

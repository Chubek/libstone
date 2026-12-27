# Parser provider SDK
`#include <shiba30/frontend_providers.hpp>`; link `Shiba30::providers`.
Factories return copyable installers. Keep an installer alive until every
installed context is destroyed (the frontend profile registry retains them).
Names identify the registered language hook. A matching profile must select
the desired parser and appropriate preprocessing and semantic services; the
providers themselves do not implicitly enable C23 semantics.

* [Tria](tria/README.md): actual in-process PEG grammar compilation and parsing.
* [Aurocks](aurocks/README.md): actual generated parser executables.
* [NeoTMG](neotmg/README.md): actual NeoTMG translation with semantic actions.
* [ASDL](../adapters/asdl/README.md): actual ASDL schema validation.
* `process_parser(name, argv, limits)`: any compatible parser executable.

## External provider protocol (version 1)
The parser reads the entire prepared, NUL-free source from standard input.
On success it exits zero and writes ONLY this wire format to standard output;
a nonzero exit reports a parse failure, with up to 2048 sanitized diagnostic
characters from stderr. All offsets are zero-based, half-open prepared byte
ranges, not original file offsets. Wire text is ASCII with UTF-8 bytes encoded
in lowercase or uppercase hexadecimal, or `-` for empty text. The record
separator is LF (no CR). Fields in N and R records are tab-separated.
Example for `foo:bar`:

```text
SHIBA30-TREE/1
AST
N	word	0	3	666f6f	-
N	word	4	7	626172	-
N	pair	0	7	-	0,1
R	2
```

N fields: literal N, kind, begin, end, hex text, child IDs (comma-separated
decimal indices or `-`). IDs are implicit zero-based record positions.
Children must precede parents and belong to exactly one parent, except the
last node, which is the root. Kind starts with an ASCII letter or underscore,
and then ASCII letters, digits, underscore, hyphen, period or colon (maximum
256 bytes). Parent spans must contain child spans; empty spans are accepted.
The optional `CST` section has the same structure as AST. If absent, the AST
is copied to CST; this does not pretend to be a token-preserving concrete
syntax tree. All nodes and both sections are validated before publication.
The protocol has no arbitrary executable commands or deserialization hooks.

For a source error the parser may write `SHIBA30-TREE/1`, then one
`ERROR<TAB>offset<TAB>message` record, and exit zero. The offset is a decimal
byte position in the prepared input; the nonempty message is hex-encoded
NUL-free UTF-8. Both lines end in LF.

`process_checker(name, argv, limits)` uses the same input and transport. Its
output begins with `SHIBA30-CHECK/1` followed by one `CHECKED` or `INCOMPLETE`
line, or one or more `ERROR` lines in the same format as a parser error.

The process driver is POSIX-specific. It uses explicit argv, not shell evaluation,
an unlinked temporary input file, bounded stdout and stderr, a new process
group and a timeout. **Use trusted locally configured executables, paths,
grammars, and plugins**; this transport is not an OS sandbox. The process
inherits its caller's environment, working directory and non-close-on-exec
descriptors. For untrusted code, run providers inside a separate OS sandbox
with no secrets, unnecessary descriptors or network. A hostile descendant
could leave its process group, and output/resource limits cannot prevent
arbitrary executable side effects. Default limits: 8 MiB input, 16 MiB output,
100,000 nodes, depth 256 and 30 seconds; Tria also has its own internal work
and recursion limits. Increase these limits deliberately.

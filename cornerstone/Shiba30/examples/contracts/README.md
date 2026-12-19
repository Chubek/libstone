# A message dialect for C23

Run these commands from the Shiba30 source directory with shiba on PATH.
The three EBNF files add a port declaration, a send statement and a receive
expression. The analyzer checks declaration order and rejects duplicate
names. It uses a single translation-unit namespace for ports.

```sh
set -- --atx-keyword declaration port port examples/contracts/port.ebnf \
       --atx-keyword statement send send examples/contracts/send.ebnf \
       --atx-keyword primary receive receive examples/contracts/receive.ebnf \
       --child send 1 identifier --lua-stage analyze examples/contracts/check.lua
shiba "$@" examples/contracts/messages.c
shiba "$@" --lua directive sh_require directives/require.lua \
           --lua directive sh_port directives/port.lua \
           --lua directive sh_scale directives/scale.lua \
           examples/contracts/generated.c
```

The two arguments after the slot are the node label and the reserved first
token. They happen to be identical here. The CLI counts children from zero.
For `send console, "ready";`, child 1 is the identifier `console`. Lua lists
start at 1, so the same node is found through `n.children[2]`.

Try the following inputs to see which layer reports a problem.

```sh
printf '%s\n' 'void f(void) { send(1); }' | shiba "$@"
printf '%s\n' 'void f(void) { send missing, "x"; }' | shiba "$@"
```

The first has the wrong syntax for a reserved statement. The second matches
the grammar but fails analysis because no port named missing was declared.
These examples produce syntax trees and diagnostics. Implement a transform
or adapter to give the nodes runtime behavior.

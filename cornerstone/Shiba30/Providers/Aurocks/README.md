# Aurocks
Build a native parser using Aurocks' grammar compiler and normal C toolchain.
Its semantic actions construct trees and its host executable reads source
from stdin and emits [SHIBA30-TREE/1](../README.md).

```sh
# from cornerstone/Shiba30
perl ../Aurocks/scripts/aurocks.pl --no-strpool Providers/Aurocks/examples/Pair.g > Pair.c
cc -std=c99 Pair.c -o Pair
printf 'foo:bar' | ./Pair
```

```cpp
auto install = shiba30::frontend::aurocks_parser("pair", "./Pair");
```

The example uses Aurocks' scannerless parser and C semantic actions, not a
handwritten replacement parser. The pair's offsets follow directly from the
exact grammar; more complex grammars must preserve scanner/parser source
locations in their semantic values. The grammar and its C actions are
trusted application code. Shiba never compiles or executes source programs;
it invokes the configured parser executable only.

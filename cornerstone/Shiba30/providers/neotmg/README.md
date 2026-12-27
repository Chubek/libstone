# NeoTMG
The adapter runs the real NeoTMG CLI with `translate GRAMMAR - --full --render`
and an optional registered-plugin file. Its grammar emits
[SHIBA30-TREE/1](../README.md), for example using semantic actions.

```sh
# from cornerstone/Shiba30
printf 'foo:bar' | ../NeoTMG/bin/neotmg translate providers/neotmg/examples/Pair.nt - --full --render --plugin providers/neotmg/examples/Pair.pl
```

```cpp
auto install = shiba30::frontend::neotmg_parser(
    "pair", "../NeoTMG/bin/neotmg", "providers/neotmg/examples/Pair.nt",
    "providers/neotmg/examples/Pair.pl");
```

The example registers two actions on NeoTMG's SDK to capture exact source
positions, encode terminal values, and emit the root. It does not handparse
the entire language or emit machine code. A language designer supplies the
grammar and actions, which may leverage NeoTMG's own translation facilities.
The grammar path must be nonempty; the plugin path is optional. Both are
trusted configuration; no source-derived option is passed on the command line.

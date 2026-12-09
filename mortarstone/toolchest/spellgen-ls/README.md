# Spellgen: learn the visibility rule for a small ls

Spellgen is a runnable DSL prototype. The `directory-list` backend owns
argument parsing, directory traversal, sorting and output. Spellgen
constructs a typed LibSynth grammar from `allow`, synthesizes a matching
rule from `example` rows, checks its grammar derivation and replays all
four Boolean pairs, then emits C++. The generated program has no LibSynth
dependency. The inputs come from the backend (`-a` and dot-prefixed name);
the learner never receives a directory path or runs a generated command.

From the extracted folder, set the path to your libstone checkout:

```sh
c++ -std=c++20 -I/path/to/libstone/firestone/libsynth spellgen.cpp -o spellgen
./spellgen ls.spell > mini-ls.cpp
c++ -std=c++17 mini-ls.cpp -o mini-ls
./mini-ls .
./mini-ls -a .
```

The example learns `(or b0 (not b1))`, i.e. `show_all || !hidden`.
Both supported search strategies prefer smaller trees. `budget` specifies
maximum nodes, search work, and retained terms; a limit or an uninhabited
spec produces an error, not a partial generated program. Change
`strategy type-directed` to `strategy bottom-up` for the other enumerator.
Remove `or` from `allow` and the four-node budget no longer suffices;
with `not` and `and`, a larger bound can learn a De Morgan equivalent.

This is not a full POSIX ls. It lists one directory including `.` and `..`
in `-a` mode, with bytewise sorting and one filename per line. It does not
implement locale collation, multiple operands, columns or metadata.

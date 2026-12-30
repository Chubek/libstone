# CLI cache

`kerncc --cache-dir DIR ...` opts into a private, local cache. The directory
is created with mode 0700 if its parent exists. Existing directories must be
owned by the current user and inaccessible to group and others; otherwise the
cache is silently bypassed. Entries contain the compiled output, which can
include source code. Delete the directory to discard them.

The cache intentionally handles only a narrow, dependency-free subset: no
preprocessor markers (including digraph/trigraph possibilities), backslashes,
double underscores, includes, defines, filters, system includes, or catalog.
All other compilations take the normal path. This avoids assuming that an AST
file list is a complete include closure or that include resolution is stable.
The key includes the source snapshot, filename, working directory, CLI options
that affect this subset, format version, executable and loaded-object contents.
Missing, unreadable, corrupt, or unwritable entries are misses; publication is
by atomic rename. The cache is not a security boundary against its owner.

Run `python3 tests/cache_regression.py build/kerncc` after building.

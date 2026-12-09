# libstone-fish

A Fish command for working in libstone. No background jobs, shell startup
hooks, custom binaries, or network access. Requires Fish 3.6+, Git and GNU
coreutils/findutils on Linux. `make`, `nvim`, and `less` are optional.

## Install

Extract the ZIP, then from the extracted `libstone-fish` directory run:

```sh
sh install.sh
```

Open a new Fish shell and run `stone help`. The installer copies two standard
Fish autoload files into `${XDG_CONFIG_HOME:-$HOME/.config}/fish`:
`functions/stone.fish` and `completions/stone.fish`. It won't overwrite a
different file or change `config.fish`. Remove those two files to uninstall.

Run `stone` anywhere inside a libstone checkout or Git worktree. To use it
outside the checkout, set a root in Fish:

```fish
set -gx LIBSTONE_ROOT ~/src/libstone
```

An explicitly set root wins over the current directory. Unset it with
`set -e LIBSTONE_ROOT` to work across multiple checkouts. Add the export to
your own `config.fish` only if you want to pin a default checkout.

## Everyday use

```fish
stone cd Cephyr                              # changes your Fish working directory
stone cd Tilly                               # finds mortarstone/tilly
stone cd                                     # checkout root
stone components                             # discover checked-out paths
stone ls millstone/kernels                   # long listing, directories first
stone dirs --sort mtime firestone            # newest directory mtime first
stone dirs --sort size millstone             # disk usage, largest first
stone files libsynth                         # Git-tracked files
stone grep synthesize_examples libsynth      # literal text, with line numbers
stone info Tilly                             # commit and local build/doc files
stone readme CCAMR                           # page a component’s README
stone page tilly/Marble.md
stone edit ./parser.cpp                      # open existing or new file
stone edit "libsynth/new source.cpp"          # quote paths with spaces
stone diff Tilly                             # unstaged changes
stone status Tilly                           # staged, unstaged, and untracked
stone make Tilly test-marble                 # runs repository build code
```

Press Tab for commands, component names, paths, sort modes, and patch actions.
`stone dirs` only sorts the display; it doesn't move or rename anything. Size
ordering uses recursive disk usage and can take time on large components.
Most commands default to the current directory when inside libstone, or the
root when outside. Explicit targets may be checkout-relative, absolute within
the checkout, or start with `./` or `../` to resolve relative to the shell.
Component shorthand is case-insensitive; a duplicate name requires a full
path. The plugin does not traverse symlinks to targets outside the checkout.
`files` and `grep` exclude untracked files. Deleted tracked paths can still
be inspected by targeting their containing directory with `diff` or `status`.

Editing honors `VISUAL`, then `EDITOR`; otherwise it uses `nvim` or `vi`.
Paging honors `PAGER`; otherwise it uses `less` at a terminal and `cat` for
redirected output. Set command options as **Fish list elements**, for
example `set -g PAGER less -R`, not a shell command string.

## Patches

Patch paths resolve relative to where you invoke the command, even when your
checkout is elsewhere. Only apply patches you trust.

```fish
stone patch stat ~/Downloads/change.patch
stone patch check ~/Downloads/change.patch   # no writes
stone patch apply ~/Downloads/change.patch   # precheck, then change working tree
stone patch am ~/Downloads/0001-add-feature.patch ~/Downloads/0002-tests.patch
```

Use `apply` for a plain diff. It doesn't stage or commit. Use `am` for mail
patches from `git format-patch`; it creates commits and requires a clean
tracked worktree and index. No automatic stash, reset, or cleanup. If `am`
stops at a conflict, the plugin leaves Git’s state for you to resolve. See
[git apply](https://git-scm.com/docs/git-apply) and
[git am](https://git-scm.com/docs/git-am).

## Tests

`sh tests/smoke.sh` uses temporary Git repositories and an isolated Fish
configuration. It tests navigation and completion, literal search, paths
with spaces, sorting, editor and pager argument passing, patch application
and mail commits, and installation conflicts. Set `FISH` to test a specific
Fish executable.

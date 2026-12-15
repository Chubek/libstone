# YANTLR editor support

Run these commands from this directory. The Neovim runtime detects `*.y1`,
highlights YANTLR syntax and configures buffer-local comments and two-space
indentation. Change `shiftwidth` to customize the indentation step.

```sh
pack="${XDG_DATA_HOME:-$HOME/.local/share}/nvim/site/pack/libstone/start"
mkdir -p "$pack"
ln -s "$PWD/neovim" "$pack/yantlr"

batdir="$(bat --config-dir)/syntaxes"
mkdir -p "$batdir"
cp bat/YANTLR.sublime-syntax "$batdir/"
bat cache --build
```

Restart Neovim, open a `.y1` file and check `:set filetype?`.
Use `gg=G` to reindent. Run the headless checks with

```sh
nvim --headless -u NONE -S neovim/tests/check.vim
```

Verify bat detection with `bat --list-languages | grep YANTLR`.
Use `bat -l YANTLR` for standard input. On Debian substitute `batcat`
if that is the installed executable. Neither add-on evaluates source code.

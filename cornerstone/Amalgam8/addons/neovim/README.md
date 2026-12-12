# Amalgam8 for Neovim

From the libstone root, link this directory as a native start package.

```sh
pack="${XDG_DATA_HOME:-$HOME/.local/share}/nvim/site/pack/libstone/start"
mkdir -p "$pack"
ln -s "$PWD/cornerstone/Amalgam8/addons/neovim" "$pack/amalgam8"
nvim cornerstone/Amalgam8/examples/Generator.am8
```

With filetype plugins, indentation and syntax enabled, *.am8 files get
Amalgam8 highlighting, semicolon comments and two spaces per list level.
Use `gg=G` to reindent. Lines beginning inside quoted source keep their
whitespace. Customize `shiftwidth` in after/ftplugin/amalgam8.vim.

Run the smoke test from the checkout root with
`nvim --headless -u NONE -n -S cornerstone/Amalgam8/addons/neovim/tests/check.vim`.

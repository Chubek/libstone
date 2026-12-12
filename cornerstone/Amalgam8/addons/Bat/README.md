# Amalgam8 for bat

Run from the libstone root. Substitute batcat if your distribution uses that name.

```sh
dest="$(bat --config-dir)/syntaxes"
mkdir -p "$dest"
cp cornerstone/Amalgam8/addon/Bat/Amalgam8.sublime-syntax "$dest/"
bat cache --build
bat --list-languages | grep -i Amalgam8
bat cornerstone/Amalgam8/examples/Generator.am8
```

Use `bat -l Amalgam8` for standard input or files without the .am8 extension.
Rebuild the cache after updating or removing the syntax file.
